#include "stereo/eyepiece_math.hpp"

#include <algorithm>
#include <cmath>

namespace bfvr::stereo::eyepiece_math
{
	namespace
	{
		constexpr float pi = 3.14159265358979f;

		float dot(const float (&a)[3], const float (&b)[3])
		{
			return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
		}

		// Least-squares circle (x^2 + y^2 + D x + E y + F = 0) through n points; false when degenerate.
		bool fit_circle(const float (*points)[2], int n, float& cx, float& cy, float& radius)
		{
			if (n < 3)
			{
				return false;
			}
			double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0, sxz = 0, syz = 0, sz = 0;
			for (int i = 0; i < n; ++i)
			{
				const double x = points[i][0], y = points[i][1], z = x * x + y * y;
				sx += x;
				sy += y;
				sxx += x * x;
				syy += y * y;
				sxy += x * y;
				sxz += x * z;
				syz += y * z;
				sz += z;
			}
			const double m[3][3]{ { sxx, sxy, sx }, { sxy, syy, sy }, { sx, sy, static_cast<double>(n) } };
			const double b[3]{ -sxz, -syz, -sz };
			const auto det = [](const double (&a)[3][3]) {
				return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
					+ a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
			};
			const double d = det(m);
			if (std::fabs(d) < 1e-30)
			{
				return false;
			}
			double solution[3]{};
			for (int c = 0; c < 3; ++c)
			{
				double mc[3][3];
				for (int r = 0; r < 3; ++r)
				{
					for (int k = 0; k < 3; ++k)
					{
						mc[r][k] = k == c ? b[r] : m[r][k];
					}
				}
				solution[c] = det(mc) / d;
			}
			cx = static_cast<float>(-solution[0] / 2.0);
			cy = static_cast<float>(-solution[1] / 2.0);
			const double r2 = static_cast<double>(cx) * cx + static_cast<double>(cy) * cy - solution[2];
			radius = r2 > 0.0 ? static_cast<float>(std::sqrt(r2)) : 0.0f;
			return std::isfinite(cx) && std::isfinite(cy) && radius > 0.0f;
		}

		const sample* at(const sample* grid, int i, int j)
		{
			return i >= 0 && j >= 0 && i < side && j < side ? &grid[j * side + i] : nullptr;
		}
	}

	sample make_sample(float ndc_x, float ndc_y, float distance, bool first_person, float sx, float sy, const frame& f)
	{
		sample s;
		if (!(sx > 0.0f && sy > 0.0f))
		{
			return s;
		}
		const float ray[3]{ ndc_x / sx, ndc_y / sy, -1.0f };
		const float ahead = dot(ray, f.along);
		if (ahead > 1e-4f)
		{
			s.slope_right = dot(ray, f.right) / ahead;
			s.slope_up = dot(ray, f.up) / ahead;
		}
		s.first_person = first_person;
		if (!(distance > 0.0f) || !std::isfinite(distance) || !(ahead > 1e-4f))
		{
			return s;
		}
		const float rel[3]{ ray[0] * distance - f.eye_point[0], ray[1] * distance - f.eye_point[1], ray[2] * distance - f.eye_point[2] };
		s.along = dot(rel, f.along);
		s.right = dot(rel, f.right);
		s.up = dot(rel, f.up);
		s.valid = true;
		return s;
	}

	void eye_in_frame(const frame& f, float (&out)[3])
	{
		const float rel[3]{ -f.eye_point[0], -f.eye_point[1], -f.eye_point[2] };
		out[0] = dot(rel, f.along);
		out[1] = dot(rel, f.right);
		out[2] = dot(rel, f.up);
	}

	eyepiece find(const sample* grid, int ci, int cj, const float (&eye)[3])
	{
		eyepiece result;
		const sample* centre = at(grid, ci, cj);
		if (!grid || !centre)
		{
			return result;
		}
		float points[directions][2]{};
		float alongs[directions]{};
		int n = 0;
		const bool closed = centre->first_person && centre->valid;
		for (int k = 0; k < directions; ++k)
		{
			const float angle = 2.0f * pi * static_cast<float>(k) / static_cast<float>(directions);
			const float c = std::cos(angle), s = -std::sin(angle);
			const sample* last = nullptr;
			const sample* inside = nullptr;
			for (int step = 1; step < side; ++step)
			{
				const sample* p = at(grid, ci + static_cast<int>(std::lround(c * step)), cj + static_cast<int>(std::lround(s * step)));
				if (!p)
				{
					break; // the grid's edge: no edge met in this direction
				}
				if (closed)
				{
					// The cap: first-person samples within 5 mm of its depth at the line; its edge where they end.
					if (!p->first_person || !p->valid || std::fabs(p->along - centre->along) > 0.005f)
					{
						last = inside;
						break;
					}
					inside = p;
				}
				else if (p->first_person)
				{
					last = p->valid ? p : nullptr;
					break;
				}
			}
			if (!last)
			{
				continue;
			}
			if (closed)
			{
				points[n][0] = last->right;
				points[n][1] = last->up;
			}
			else
			{
				points[n][0] = last->slope_right;
				points[n][1] = last->slope_up;
			}
			alongs[n] = last->along;
			++n;
		}
		result.edge = n;
		if (n < directions * 3 / 8)
		{
			return result;
		}
		float cx = 0.0f, cy = 0.0f, radius = 0.0f;
		if (!fit_circle(points, n, cx, cy, radius))
		{
			return result;
		}
		if (closed)
		{
			result.along = centre->along;
			result.centre[0] = cx;
			result.centre[1] = cy;
			result.radius = radius;
		}
		else
		{
			std::sort(alongs, alongs + n);
			const float along = alongs[n / 2];
			const float distance = along - eye[0]; // from the eye to the disc, along the line
			if (!(distance > 0.01f))
			{
				return result;
			}
			result.along = along;
			result.centre[0] = eye[1] + cx * distance;
			result.centre[1] = eye[2] + cy * distance;
			result.radius = radius * distance;
		}
		const float off = std::sqrt(result.centre[0] * result.centre[0] + result.centre[1] * result.centre[1]);
		// The line may pass beside the eyepiece (a hip estimate a few mm off the optic's axis): that
		// is what the measured axis corrects (arm_pose set_sight_axis_offset). Farther off is no eyepiece of this line's.
		if (!(result.radius > 0.003f && result.radius < 0.05f) || !(result.along > -0.05f && result.along < 0.4f) || off > 1.5f * result.radius + 0.002f)
		{
			return eyepiece{ kind::none, 0.0f, { 0.0f, 0.0f }, 0.0f, n };
		}
		result.found = closed ? kind::closed : kind::open;
		return result;
	}

	const entry& observe(memory& m, std::uint64_t key, const float (&centre)[3], float radius)
	{
		entry* e = nullptr;
		for (entry& candidate : m.entries)
		{
			if (candidate.key == key && candidate.agreeing > 0)
			{
				e = &candidate;
				break;
			}
		}
		const auto start = [&](entry& target) {
			target = entry{};
			target.key = key;
			for (int i = 0; i < 3; ++i)
			{
				target.centre[i] = centre[i];
			}
			target.radius = radius;
			target.agreeing = 1;
			target.confirmed = confirm_after <= 1;
		};
		if (!e)
		{
			entry& target = m.entries[m.next];
			m.next = (m.next + 1) % static_cast<int>(sizeof(m.entries) / sizeof(m.entries[0]));
			start(target);
			return target;
		}
		const float d[3]{ centre[0] - e->centre[0], centre[1] - e->centre[1], centre[2] - e->centre[2] };
		const bool agrees = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) < 0.003f && std::fabs(radius - e->radius) < 0.0015f;
		if (agrees)
		{
			const float w = 1.0f / static_cast<float>(std::min(e->agreeing + 1, 8));
			for (int i = 0; i < 3; ++i)
			{
				e->centre[i] += (centre[i] - e->centre[i]) * w;
			}
			e->radius += (radius - e->radius) * w;
			++e->agreeing;
			e->disagreeing = 0;
			e->confirmed = e->confirmed || e->agreeing >= confirm_after;
			return *e;
		}
		if (e->confirmed && ++e->disagreeing < confirm_after)
		{
			return *e;
		}
		start(*e);
		return *e;
	}

	const entry* lookup(const memory& m, std::uint64_t key)
	{
		for (const entry& e : m.entries)
		{
			if (e.key == key && e.agreeing > 0)
			{
				return &e;
			}
		}
		return nullptr;
	}

	bool disc_clip(const float (&centre)[3], const float (&along)[3], const float (&right)[3], float radius, const projection& p, float nearer,
		float (&clip)[disc_points][4])
	{
		const float length = std::sqrt(dot(along, along));
		if (!(length > 1e-4f) || !(radius > 0.0f) || !(p.sx > 0.0f && p.sy > 0.0f) || p.b == 0.0f)
		{
			return false;
		}
		const float a[3]{ along[0] / length, along[1] / length, along[2] / length };
		// The disc's own axes, square to the line: right made square to it, up = along x right.
		const float along_right = dot(right, a);
		float r[3]{ right[0] - a[0] * along_right, right[1] - a[1] * along_right, right[2] - a[2] * along_right };
		const float r_length = std::sqrt(dot(r, r));
		if (!(r_length > 1e-4f))
		{
			return false;
		}
		for (float& v : r)
		{
			v /= r_length;
		}
		const float u[3]{ a[1] * r[2] - a[2] * r[1], a[2] * r[0] - a[0] * r[2], a[0] * r[1] - a[1] * r[0] };
		for (int k = 0; k < disc_points; ++k)
		{
			const float angle = 2.0f * pi * static_cast<float>(k) / static_cast<float>(disc_points);
			const float c = std::cos(angle) * radius, s = std::sin(angle) * radius;
			const float v[3]{ centre[0] + r[0] * c + u[0] * s, centre[1] + r[1] * c + u[1] * s, centre[2] + r[2] * c + u[2] * s };
			const float distance = -v[2];
			const float depth_distance = distance - nearer;
			if (!(depth_distance > 0.001f))
			{
				return false;
			}
			clip[k][0] = p.sx * v[0];
			clip[k][1] = p.sy * v[1];
			clip[k][2] = (p.b / depth_distance - p.a) * distance; // z / w is the depth of the nearer point on the same ray
			clip[k][3] = distance;
		}
		return true;
	}

	float depth_distance(const projection& p, float depth)
	{
		return depth + p.a != 0.0f ? p.b / (depth + p.a) : -1.0f;
	}
}
