#pragma once

// O2 (docs/tasks/optics-architecture.md): one model of how light comes through any magnifying optic to the eye, in
// place of the switches that made the picture pop in (an eye box around the line, a 3 cm render reach, a closed
// virtual eyepiece). An afocal telescope passes the world at slope / power through its exit pupil, a disc at the eye
// point; a ray from the eye at slope s off the sight line shows the world when it crosses that disc and lies inside
// the field stop. So a real scope's picture grows from a bright spot as the eye comes up behind it, narrows to a
// tunnel when the eye is too far back or pressed in, and shows the crescent "scope shadow" off axis: continuous in the
// eye's position, never a switch. Engine-free; tests/optic_model_test.cpp. The glass shader (stereo/eye_pass
// ps_glass) evaluates light() per pixel with the same numbers.
namespace bfvr::stereo::optic_model
{
	struct optic
	{
		float power{ 1.0f };
		float field{ 0.38f };       // apparent half field (slope): the field stop
		float exit_pupil{ 0.015f }; // radius, metres (the catalog's, floored by the VR eye box setting)
	};

	// The eye in the optic's frame: its origin the game's eye point on the sight line (where the game's own aim puts
	// the eye: the exit pupil), right and up the gun's, behind = metres back along the line from it (negative: in front).
	struct eye_place
	{
		float right{};
		float up{};
		float behind{};
	};

	// The edge of the exit pupil is soft over the eye's own pupil and a share of the exit pupil (the eye is no point,
	// and a headset eye wanders): metres.
	float edge(const optic& o);
	// Light (0..1) through the optic along the ray at `slope` (right, up) off the sight line, seen from `eye`.
	float light(const optic& o, const eye_place& eye, const float (&slope)[2]);
	// How far (metres) inside the reach of any light the eye is: > 0 some slope in the field passes light, <= 0 none. The
	// scope picture is wanted from a margin below 0, so it is ready before the first light comes through.
	float reach(const optic& o, const eye_place& eye);
	// The eye's place from the game's eye point seen from the eye (eye at the origin) and the gun's axes, all in one
	// space (unit vectors, `along` pointing out of the optic toward the target).
	eye_place place(const float (&eye_point)[3], const float (&right)[3], const float (&up)[3], const float (&along)[3]);
}
