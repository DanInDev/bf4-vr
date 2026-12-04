// Checks stereo/eyepiece_math: the eyepiece found in a synthetic eye render's first-person stencil and depth round the
// sight line (an open housing ring, a closed cap), and the per-gun memory that confirms it.
#include <cmath>
#include <cstdio>
#include <vector>

#include "stereo/eyepiece_math.hpp"

using namespace bfvr::stereo::eyepiece_math;

namespace
{
	int failures = 0;

	void expect(bool condition, const char* what)
	{
		if (!condition)
		{
			std::printf("FAIL: %s\n", what);
			++failures;
		}
	}

	bool near(float a, float b, float tolerance)
	{
		return std::fabs(a - b) <= tolerance;
	}

	// The eye at the view origin looking along the line (-z); the game's eye point 'behind' metres ahead of it, off by
	// (eye_right, eye_up). A plane of the housing at 'depth' metres ahead of the eye point: first-person where 'solid' says.
	template <class Solid>
	std::vector<sample> render(float behind, float eye_right, float eye_up, float depth, float step, Solid solid, frame& f)
	{
		f = frame{};
		f.eye_point[0] = -eye_right;
		f.eye_point[1] = -eye_up;
		f.eye_point[2] = -behind;
		std::vector<sample> grid(side * side);
		for (int j = 0; j < side; ++j)
		{
			for (int i = 0; i < side; ++i)
			{
				const float x = (i - side / 2) * step, y = -(j - side / 2) * step;
				const float t = depth + behind; // view distance to the plane (the ray's along is 1 per metre of view depth)
				const float r = t * x + eye_right, u = t * y + eye_up;
				const bool hit = solid(r, u);
				grid[j * side + i] = make_sample(x, y, hit ? t : 50.0f, hit, 1.0f, 1.0f, f);
			}
		}
		return grid;
	}
}

int main()
{
	// An ACOG-like rear opening: 10.5 cm ahead of the eye point, 1.1 cm across, centred 0.7 mm left and 2.5 mm down.
	{
		frame f;
		const float cx = -0.0007f, cy = -0.0025f;
		const auto ring = [&](float r, float u) {
			const float d = std::sqrt((r - cx) * (r - cx) + (u - cy) * (u - cy));
			return d >= 0.011f && d <= 0.03f;
		};
		for (const float behind : { 0.04f, 0.08f, 0.14f })
		{
			const std::vector<sample> grid = render(behind, 0.0005f, -0.001f, 0.105f, 0.0015f, ring, f);
			float eye[3]{};
			eye_in_frame(f, eye);
			expect(near(eye[0], -behind, 1e-5f) && near(eye[1], 0.0005f, 1e-5f) && near(eye[2], -0.001f, 1e-5f), "the eye in the optic frame");
			const eyepiece e = find(grid.data(), side / 2, side / 2, eye);
			expect(e.found == kind::open, "an open eyepiece");
			expect(near(e.along, 0.105f, 0.001f), "its depth");
			expect(near(e.radius, 0.011f, 0.0006f), "its radius");
			expect(near(e.centre[0], cx, 0.0006f) && near(e.centre[1], cy, 0.0006f), "its centre off the line");
		}
	}
	// A closed cap (the hip model of a rifle scope): 12 cm ahead, 2 cm across.
	{
		frame f;
		const auto cap = [](float r, float u) { return std::sqrt(r * r + u * u) <= 0.02f; };
		const std::vector<sample> grid = render(0.06f, 0.0f, 0.0f, 0.12f, 0.003f, cap, f);
		float eye[3]{};
		eye_in_frame(f, eye);
		const eyepiece e = find(grid.data(), side / 2, side / 2, eye);
		expect(e.found == kind::closed && near(e.along, 0.12f, 0.001f) && near(e.radius, 0.02f, 0.001f), "a closed cap");
	}
	// The line along the cap's edge (the SRS's hip estimate: 7 mm beside the centre of a 7.4 mm cap): found, centre aside.
	{
		frame f;
		const auto cap = [](float r, float u) { return std::sqrt((r - 0.007f) * (r - 0.007f) + u * u) <= 0.0074f; };
		const std::vector<sample> grid = render(0.06f, 0.0f, 0.0f, 0.127f, 0.0015f, cap, f);
		float eye[3]{};
		eye_in_frame(f, eye);
		const eyepiece e = find(grid.data(), side / 2, side / 2, eye);
		expect(e.found == kind::closed && near(e.centre[0], 0.007f, 0.0006f) && near(e.centre[1], 0.0f, 0.0006f) && near(e.radius, 0.0074f, 0.0006f),
			"a cap beside the line");
	}
	// Nothing round the line, or a hole far wider than any eyepiece: none.
	{
		frame f;
		const auto nothing = [](float, float) { return false; };
		const std::vector<sample> grid = render(0.06f, 0.0f, 0.0f, 0.1f, 0.0015f, nothing, f);
		float eye[3]{};
		eye_in_frame(f, eye);
		expect(find(grid.data(), side / 2, side / 2, eye).found == kind::none, "no edge, no eyepiece");
		const auto wide = [](float r, float u) { return std::sqrt(r * r + u * u) > 0.07f; };
		const std::vector<sample> wide_grid = render(0.02f, 0.0f, 0.0f, 0.1f, 0.01f, wide, f);
		expect(find(wide_grid.data(), side / 2, side / 2, eye).found == kind::none, "a 7 cm hole is no eyepiece");
	}
	// The memory: confirmed after three agreeing measurements, kept through one stray, replaced after three.
	{
		memory m;
		const float a[3]{ 0.10f, 0.03f, -0.04f }, a2[3]{ 0.101f, 0.0305f, -0.04f }, b[3]{ 0.14f, 0.03f, -0.04f };
		expect(!observe(m, 7, a, 0.011f).confirmed, "one measurement is not confirmed");
		expect(!observe(m, 7, a2, 0.0112f).confirmed, "two are not");
		const entry& e = observe(m, 7, a, 0.011f);
		expect(e.confirmed && near(e.centre[0], 0.1003f, 0.0005f), "three agreeing are, averaged");
		expect(observe(m, 7, b, 0.011f).confirmed && near(lookup(m, 7)->centre[0], 0.1003f, 0.0005f), "a stray keeps the confirmed one");
		observe(m, 7, b, 0.011f);
		const entry& replaced = observe(m, 7, b, 0.011f);
		expect(near(replaced.centre[0], 0.14f, 1e-5f) && !replaced.confirmed, "three strays in a row start again");
		expect(lookup(m, 8) == nullptr && observe(m, 8, a, 0.011f).key == 8 && lookup(m, 7) != nullptr, "keys apart");
	}
	// O3: the eyepiece disc in clip space: its outline where the eye sees the rim, its depth 3 mm nearer on the same ray.
	{
		const projection p{ 0.9324f, 1.125f, -1.0f, -0.06f };
		const float centre[3]{ 0.004f, -0.03f, -0.17f }, along[3]{ 0.0f, 0.1f, -2.0f }, right[3]{ 1.0f, 0.0f, 0.3f };
		float clip[disc_points][4]{};
		expect(disc_clip(centre, along, right, 0.011f, p, 0.003f, clip), "a disc ahead of the eye");
		bool on_rim = true, nearer = true, square = true;
		const float length = std::sqrt(0.01f + 4.0f);
		for (const auto& c : clip)
		{
			// Back to view space from the outline (x / w and y / w are the projected point, w its distance).
			const float v[3]{ c[0] / c[3] / p.sx * c[3], c[1] / c[3] / p.sy * c[3], -c[3] };
			const float d[3]{ v[0] - centre[0], v[1] - centre[1], v[2] - centre[2] };
			on_rim = on_rim && near(std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), 0.011f, 1e-5f);
			square = square && near((d[1] * along[1] + d[2] * along[2]) / length, 0.0f, 1e-5f);
			nearer = nearer && near(depth_distance(p, c[2] / c[3]), c[3] - 0.003f, 2e-5f);
		}
		expect(on_rim, "the outline on the eyepiece's rim");
		expect(square, "the disc square to the sight line");
		expect(nearer, "its depth 3 mm nearer");
		expect(near(depth_distance(p, 1.0f - 0.06f / 0.2f), 0.2f, 1e-5f), "depth back to distance");
		const float behind[3]{ 0.0f, 0.0f, 0.002f };
		expect(!disc_clip(behind, along, right, 0.011f, p, 0.003f, clip), "a disc at the eye is not drawn");
		const float parallel[3]{ 0.0f, 0.05f, -1.0f };
		expect(!disc_clip(centre, parallel, parallel, 0.011f, p, 0.003f, clip), "right along the line is no axis");
	}

	if (failures == 0)
	{
		std::printf("eyepiece_math: all checks passed\n");
	}
	return failures == 0 ? 0 : 1;
}
