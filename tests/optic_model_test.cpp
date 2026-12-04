// Checks stereo/optic_model (O2): light through an optic's exit pupil and field stop as the eye moves behind it. The
// property the owner asked for (2026-12-04, "the scope spawns in"): the picture grows continuously as the eye comes
// up, with no switch anywhere along the way.
#include <cmath>
#include <cstdio>
#include <limits>

#include "stereo/optic_model.hpp"

using namespace bfvr::stereo::optic_model;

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

	float at(const optic& o, const eye_place& e, float sx, float sy)
	{
		const float slope[2]{ sx, sy };
		return light(o, e, slope);
	}
}

int main()
{
	const optic acog{ 2.74f, 0.38f, 0.015f };

	// On the eye point: the whole field, dark past the field stop.
	expect(at(acog, {}, 0.0f, 0.0f) == 1.0f && at(acog, {}, 0.3f, 0.0f) == 1.0f && at(acog, {}, 0.0f, -0.3f) == 1.0f, "on the eye point: the whole field");
	expect(at(acog, {}, 0.38f, 0.0f) == 0.0f && at(acog, {}, 0.3f, 0.3f) == 0.0f, "past the field stop: dark");

	// Off the line at the eye point: all slopes alike, full inside the exit pupil, dark past its soft edge.
	const float soft = edge(acog);
	expect(soft > 0.0f && soft < acog.exit_pupil, "the edge is softer than a point and narrower than the pupil");
	expect(at(acog, { acog.exit_pupil - soft - 0.001f, 0, 0 }, 0.1f, 0.0f) == 1.0f, "inside the exit pupil: full");
	expect(at(acog, { 0, acog.exit_pupil + soft + 0.001f, 0 }, 0.1f, 0.0f) == 0.0f, "past it: dark");
	const float half = at(acog, { acog.exit_pupil, 0, 0 }, 0.0f, 0.0f);
	expect(half > 0.4f && half < 0.6f, "on its edge: half");

	// Too far back on the line: a tunnel (light only within exit pupil / behind of the line), centre still bright.
	const eye_place back{ 0, 0, 0.10f };
	expect(at(acog, back, 0.0f, 0.0f) == 1.0f, "10 cm back, on the line: the centre is bright");
	expect(at(acog, back, 0.08f, 0.0f) == 1.0f && at(acog, back, 0.30f, 0.0f) == 0.0f, "10 cm back: a tunnel ~0.15 wide, not the whole field");
	const eye_place pressed{ 0, 0, -0.10f };
	expect(at(acog, pressed, 0.30f, 0.0f) == 0.0f && at(acog, pressed, 0.0f, 0.0f) == 1.0f, "pressed 10 cm in front: the same tunnel");

	// Off the line and back: the scope shadow, a crescent on the side away from the eye's offset.
	const eye_place aside{ 0.015f, 0, 0.05f };
	expect(at(acog, aside, -0.25f, 0.0f) > 0.9f, "1.5 cm right, 5 cm back: bright looking left");
	expect(at(acog, aside, 0.25f, 0.0f) == 0.0f, "and dark looking right: the crescent");

	// No switch: along an approach from 40 cm back and 4 cm off to the eye point, light at every slope changes by small
	// steps, and the lit share of the field grows from nothing to all of it.
	float previous[5]{};
	float previous_share = -1.0f;
	float biggest_step = 0.0f;
	bool share_grows = true;
	for (int n = 0; n <= 200; ++n)
	{
		const float t = 1.0f - n / 200.0f;
		const eye_place e{ 0.04f * t, -0.02f * t, 0.40f * t };
		const float slopes[5]{ 0.0f, 0.1f, -0.2f, 0.3f, -0.35f };
		for (int i = 0; i < 5; ++i)
		{
			const float now = at(acog, e, slopes[i], 0.5f * slopes[i]);
			if (n > 0)
			{
				biggest_step = std::fmax(biggest_step, std::fabs(now - previous[i]));
			}
			previous[i] = now;
		}
		int lit = 0, total = 0;
		for (float sx = -0.4f; sx <= 0.4f; sx += 0.02f)
		{
			for (float sy = -0.4f; sy <= 0.4f; sy += 0.02f)
			{
				++total;
				lit += at(acog, e, sx, sy) > 0.5f ? 1 : 0;
			}
		}
		const float share = static_cast<float>(lit) / total;
		share_grows = share_grows && share >= previous_share - 0.01f;
		previous_share = share;
	}
	expect(biggest_step < 0.25f, "the approach: no slope's light jumps between 2 mm steps");
	expect(share_grows, "the approach: the lit field only grows");
	expect(previous_share > 0.55f, "the approach ends with the whole field lit");

	// Reach agrees with light: none anywhere when reach <= 0, some when it is > 0.
	const eye_place far_off{ 0.20f, 0, 0.05f };
	expect(reach(acog, far_off) < 0.0f && at(acog, far_off, -0.37f, 0.0f) == 0.0f, "20 cm aside: out of reach, dark");
	const eye_place far_back{ 0.05f, 0, 0.30f };
	expect(reach(acog, far_back) > 0.0f && at(acog, far_back, -0.05f / 0.30f, 0.0f) == 1.0f, "30 cm back, 5 cm aside: in reach, a bright spot where the ray meets the pupil");
	expect(reach(acog, {}) > 0.0f, "on the eye point: in reach");

	// A wider exit pupil (the VR eye box floor) is more forgiving: the same eye gets light.
	const optic forgiving{ 2.74f, 0.38f, 0.03f };
	expect(at(forgiving, { 0.025f, 0, 0 }, 0.0f, 0.0f) > 0.5f && at(acog, { 0.025f, 0, 0 }, 0.0f, 0.0f) == 0.0f, "a 3 cm eye box passes what 1.5 cm does not");

	// The eye's place from the eye point as seen from the eye.
	const float right[3]{ 1, 0, 0 }, up[3]{ 0, 1, 0 }, along[3]{ 0, 0, -1 };
	const float point[3]{ -0.01f, 0.02f, -0.07f }; // 7 cm ahead, 1 cm left, 2 cm up of the eye
	const eye_place p = place(point, right, up, along);
	expect(std::fabs(p.right - 0.01f) < 1e-6f && std::fabs(p.up + 0.02f) < 1e-6f && std::fabs(p.behind - 0.07f) < 1e-6f,
		"the eye 1 cm right of, 2 cm below and 7 cm behind the eye point");

	// Bad numbers give no light.
	const float nan = std::numeric_limits<float>::quiet_NaN();
	expect(at(optic{ 2.0f, 0.38f, nan }, {}, 0, 0) == 0.0f && at(acog, { nan, 0, 0 }, 0, 0) == 0.0f && reach(acog, { 0, nan, 0 }) < 0.0f, "NaN: dark");

	if (failures == 0)
	{
		std::printf("optic_model: all checks passed\n");
	}
	return failures == 0 ? 0 : 1;
}
