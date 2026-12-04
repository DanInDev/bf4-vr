#pragma once

#include <cstdint>

// O1/O3 (docs/optics.md): the optic's eyepiece as the eye sees it, found in an eye render's depth-stencil round the sight
// line. The first-person stencil bit marks the gun and the depth gives where it is: walking out from the line, the first
// first-person sample in each direction is the edge of what the eye sees through the optic. The eyepiece is the disc at
// those edges' median depth with their angular size (one disc that looks right from the eye's distance, whatever ring of
// the housing limits the view). A closed eyepiece (the hip model's cap on the line) is the cap. The same optic sits at a
// different place on each gun (ACOG: 10.5 to 14.6 cm ahead of the eye point on the M39, M16A4 and AK-12), so the finder
// measures each gun's own and remembers it in the gun's frame. Engine-free; tests/eyepiece_math_test.cpp.
namespace bfvr::stereo::eyepiece_math
{
	constexpr int side = 128;      // grid samples per side
	constexpr int directions = 64; // walks out from the line

	// The optic frame in an eye's view space (x right, y up, -z ahead; the eye at the origin): the game's eye point on the
	// sight line and the line's axes (along, the gun's right and up square to it).
	struct frame
	{
		float eye_point[3]{};
		float along[3]{ 0.0f, 0.0f, -1.0f };
		float right[3]{ 1.0f, 0.0f, 0.0f };
		float up[3]{ 0.0f, 1.0f, 0.0f };
	};

	// One grid sample: its surface point in the optic frame (metres from the eye point) and its ray's slopes off the line.
	struct sample
	{
		bool valid{};
		bool first_person{};
		float along{}, right{}, up{};
		float slope_right{}, slope_up{};
	};

	// The sample of the texel at (ndc_x, ndc_y) whose surface lies distance metres ahead of the eye (view -z); sx, sy: the
	// projection's scales.
	sample make_sample(float ndc_x, float ndc_y, float distance, bool first_person, float sx, float sy, const frame& f);

	// The eye (view origin) in the optic frame: along (negative behind the eye point), right, up.
	void eye_in_frame(const frame& f, float (&out)[3]);

	enum class kind : int
	{
		none = 0,
		open = 1,   // see-through: the disc at the edges' depth
		closed = 2, // a cap on the line
	};

	struct eyepiece
	{
		kind found{ kind::none };
		float along{};       // metres ahead of the eye point
		float centre[2]{};   // right, up of the disc's centre off the line (metres)
		float radius{};
		int edge{};          // directions that met the edge
	};

	// grid: side * side samples, row-major (j * side + i); (ci, cj) the sample nearest the line; eye: eye_in_frame.
	eyepiece find(const sample* grid, int ci, int cj, const float (&eye)[3]);

	// Per gun and optic (key): measurements in the gun's frame, confirmed when three agree (centre within 3 mm, radius
	// within 1.5 mm). A confirmed entry is replaced only after three disagreeing measurements in a row.
	struct entry
	{
		std::uint64_t key{};
		float centre[3]{};
		float radius{};
		int agreeing{};
		int disagreeing{};
		bool confirmed{};
	};
	struct memory
	{
		entry entries[16]{};
		int next{};
	};
	constexpr int confirm_after = 3;
	// The entry after this measurement.
	const entry& observe(memory& m, std::uint64_t key, const float (&centre)[3], float radius);
	const entry* lookup(const memory& m, std::uint64_t key);

	// O3: the eyepiece's glass as a disc square to the sight line, in an eye render's clip space, so it can be drawn with the
	// game's depth buffer bound (the first-person gun, hands and rim in front of it cover it). The game's projection: x and y
	// scales, and depth = b / distance - a (re/notes/weapon.md "Eyepiece census": a = -1, b = -0.06). 'nearer' moves the disc's
	// depth (not its outline) that far toward the eye, so the rim it sits on does not cover it.
	struct projection
	{
		float sx{}, sy{}, a{}, b{};
	};
	constexpr int disc_points = 48;
	// The disc's rim, disc_points clip positions in turn (a triangle fan from the first); false when the disc is not wholly
	// ahead of the eye or the axes or the projection are degenerate.
	bool disc_clip(const float (&centre)[3], const float (&along)[3], const float (&right)[3], float radius, const projection& p, float nearer,
		float (&clip)[disc_points][4]);
	// The view distance a depth value stands for (the inverse of the projection's depth).
	float depth_distance(const projection& p, float depth);
}
