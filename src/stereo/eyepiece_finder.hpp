#pragma once

#include <d3d11.h>

#include <cstdint>
#include <string>

#include "stereo/eyepiece_math.hpp"

// O1/O3 (docs/optics.md): measures the held optic's eyepiece on the gun in hand from the eye render itself. At a lens draw
// (the first-person gun drawn, its stencil bit 0x20 and depth in the bound depth-stencil) with an eye behind the optic, the
// depth-stencil is copied and a grid round the sight line read back; stereo/eyepiece_math finds the eyepiece and keeps it
// in the gun's frame once three readings agree. The virtual eyepiece (eye_pass) then sits on the optic's own housing,
// whatever gun carries it. Setting eyepiece_finder.
namespace bfvr::stereo
{
	// What the eye render knows at a lens draw.
	struct eyepiece_request
	{
		std::uint64_t key{};             // gun and optic (scope: optic_key_now)
		eyepiece_math::frame frame;      // the optic frame in this eye's view space
		float sx{}, sy{};                // projection scales
		float depth_a{}, depth_b{};      // view depth = depth_b / (depth + depth_a)
		float viewport[4]{};             // x, y, width, height
		float view_to_gun[3][4]{};       // rows: gun point = rotation * view point + translation (column 3)
	};

	// Render thread, at a lens draw with the eye render's depth-stencil bound: reads back an earlier measurement; with
	// request (null: none wanted), starts one.
	void eyepiece_finder_step(ID3D11DeviceContext* context, ID3D11DepthStencilView* depth, const eyepiece_request* request);
	// Whether a measurement of key would be taken now (on, not confirmed, none in flight, 100 ms since the last).
	bool eyepiece_finder_wants(std::uint64_t key);
	// The confirmed eyepiece of key: its centre in the gun's frame (Wep_Root axes, metres from it) and radius.
	bool eyepiece_measured(std::uint64_t key, float (&centre_gun)[3], float& radius);
	void set_eyepiece_finder(bool on);
	// Pipe optic: the finder's state.
	std::string eyepiece_finder_report();
}
