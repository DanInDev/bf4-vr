#include "stereo/optic_model.hpp"

#include <cmath>

namespace bfvr::stereo::optic_model
{
	namespace
	{
		constexpr float eye_pupil = 0.002f;     // radius, metres: a daylight pupil
		constexpr float exit_soft_share = 0.35f; // of the exit pupil's radius

		float smooth(float from, float to, float x)
		{
			const float t = std::fmin(1.0f, std::fmax(0.0f, (x - from) / (to - from)));
			return t * t * (3.0f - 2.0f * t);
		}

		bool usable(const optic& o)
		{
			return std::isfinite(o.power) && o.power > 0.0f && std::isfinite(o.field) && o.field > 0.0f && std::isfinite(o.exit_pupil) && o.exit_pupil > 0.0f;
		}

		bool usable(const eye_place& e)
		{
			return std::isfinite(e.right) && std::isfinite(e.up) && std::isfinite(e.behind);
		}
	}

	float edge(const optic& o)
	{
		return std::fmax(eye_pupil, exit_soft_share * o.exit_pupil);
	}

	float light(const optic& o, const eye_place& eye, const float (&slope)[2])
	{
		if (!usable(o) || !usable(eye) || !std::isfinite(slope[0]) || !std::isfinite(slope[1]))
		{
			return 0.0f;
		}
		// Where the ray crosses the exit pupil's plane (the eye point's), off the line.
		const float x = eye.right + slope[0] * eye.behind, y = eye.up + slope[1] * eye.behind;
		const float soft = edge(o);
		const float pupil = 1.0f - smooth(o.exit_pupil - soft, o.exit_pupil + soft, std::sqrt(x * x + y * y));
		const float field = 1.0f - smooth(0.85f * o.field, o.field, std::sqrt(slope[0] * slope[0] + slope[1] * slope[1]));
		return pupil * field;
	}

	float reach(const optic& o, const eye_place& eye)
	{
		if (!usable(o) || !usable(eye))
		{
			return -1.0f;
		}
		// The closest any ray in the field passes the exit pupil's centre: |e + s b| over |s| < field.
		const float off = std::sqrt(eye.right * eye.right + eye.up * eye.up);
		const float closest = std::fmax(0.0f, off - o.field * std::fabs(eye.behind));
		return o.exit_pupil + edge(o) - closest;
	}

	eye_place place(const float (&eye_point)[3], const float (&right)[3], const float (&up)[3], const float (&along)[3])
	{
		// The eye is at the origin: its offset from the eye point is minus the point.
		const auto dot = [](const float (&a)[3], const float (&b)[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
		return { -dot(eye_point, right), -dot(eye_point, up), dot(eye_point, along) };
	}
}
