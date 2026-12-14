#pragma once

#include <cstdint>
#include <string>

#include "body/arm_pose.hpp"
#include "stereo/tracking.hpp"

// Magnified sights (live setting scope): while the game aims down a sight that zooms its world view
// (the AK-12's flip magnifier: 45 -> 27 deg), the world is rendered a third time from the sight, along
// the sight line, with the lens's narrow FOV (stereo/eye_pass), and that picture is shown on the lens
// as a quad (xr/theater). The world view itself keeps the headset's FOV.
namespace bfvr::stereo
{
	// Game thread, each view copy, before the headset's FOV replaces the game's: game_fov_y is the
	// vertical world FOV the game asked for (radians), rendered_eye the eye this copy renders (LOCAL).
	void scope_on_view_copy(float game_fov_y, const pose& rendered_eye, const head_sample& head);

	struct scope_request
	{
		bool active{};
		pose relative;         // the scope camera in the rendered eye's frame
		float render_fov_y{};  // radians
		float crop{};          // fraction of the render's height the lens circle covers
		pose quad;             // the lens, OpenXR LOCAL
		float quad_size{};     // metres
		float magnification{};
		int eye{};             // the eye behind the sight (0 = left): only it sees the lens picture
		std::uint64_t at{};    // GetTickCount64
	};
	// The latest request; inactive when not aiming through a magnifying sight or the gun is not tracked.
	scope_request latest_scope_request();

	// #139: the held optic's selected level as the game's data has it (weapon::zoom_power, else the learned zoom or the
	// name table): 1 for a red dot or holo, the magnification for a scope or a flipped magnifier; 0 when unknown.
	// Any thread (the eye pass's lens glass reads it).
	float optic_power_now();
	// #140: the vertical FOV, degrees, of the zoom level the held optic's reticle belongs to (lens_math::reticle_level_fov:
	// a flipped magnifier keeps its red dot's level), from the game's data; 0 when unknown.
	float optic_level_fov_now();
	// #145: the held optic's identity (the gun and its selected level; 0 when none) and whether that level is a flip
	// magnifier (it has its own open glass, never a virtual eyepiece). Any thread.
	std::uint64_t optic_id_now();
	// O1: the gun, its optic's unlock name and the selected level (0 when none): the eyepiece finder's key.
	std::uint64_t optic_key_now();
	// The drawn gun and its optic (FNV of both names; 0 before the first reading), and whether that optic's zoom model is
	// a black card (the catalog's zoom_card: the rifle scopes). Any thread.
	std::uint64_t gun_kit_now();
	bool optic_zoom_card_now();
	// #185: the radius around the sight line within which the optic's reticle quad is its glass (weapon::reticle_window_for).
	float optic_window_now();
	bool optic_is_magnifier_now();
	// #166: the held optic's weapon::optic_vision (0 day, 1 night vision, 2 thermal). Any thread.
	int optic_vision_now();
	// O1/O2: the held optic's field stop (slope) and exit pupil (radius, metres) from its catalog record (weapon/optic_catalog).
	float optic_field_now();
	float optic_exit_pupil_now();
	// O3 step: the held optic's eyepiece, metres ahead of the game's eye point on the line, and its radius: the catalog's
	// typical one (the same optic sits differently on each gun: stereo/eyepiece_finder measures the gun's own and wins once
	// confirmed), else 14.8 cm and 2 cm. True when the catalog knows it (false: the stand-in).
	bool optic_eyepiece_now(float& distance, float& radius);
	// O4: the held optic's eye relief (metres behind its eyepiece, the real optic's; 0 unknown), and where its exit pupil is
	// in tracking space: that far behind this gun's measured eyepiece (else the catalog's), on the line `direction` (unit,
	// out of the optic) through the game's eye point; the eye point itself when neither eyepiece nor relief is known.
	float optic_eye_relief_now();
	void optic_pupil(const body::weapon_points& points, const float (&direction)[3], float (&pupil)[3]);
	// Pipe "optic": the held optic's catalog record, the sighting eye in its frame and the optic model's reach, and the
	// eye pass's glass counters.
	std::string optic_report();

	// Pipe "scope": the game FOVs, magnification, request and the eye pass's scope renders.
	std::string scope_report();
}
