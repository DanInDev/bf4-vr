#include "weapon/optics.hpp"

#include <cmath>

#include "weapon/optic_catalog.hpp"

namespace bfvr::weapon
{
	optic_info classify_optic(const char* unlock_name)
	{
		// O1: the optic catalog holds every optic's record (weapon/optic_catalog, docs/optics.md).
		const optic_record* found = find_optic(unlock_name);
		return found ? optic_info{ found->kind, found->power, found->clear_at_hip } : optic_info{};
	}

	void add_optic(gun_optics& gun, const char* unlock_name)
	{
		const optic_info optic = classify_optic(unlock_name);
		switch (optic.kind)
		{
		case optic_kind::reflex:
			gun.reflex = true;
			gun.reflex_clear = optic.clear_at_hip;
			break;
		case optic_kind::magnifier:
			gun.magnifier = true;
			break;
		case optic_kind::magnified:
			gun.magnified = true;
			gun.magnification = optic.magnification;
			break;
		default:
			break;
		}
	}

	bool needs_game_aim(const gun_optics& gun, bool glass)
	{
		if (!glass)
		{
			return !(gun.reflex && gun.reflex_clear && !gun.magnifier && !gun.magnified);
		}
		const bool irons = !gun.reflex && !gun.magnified && !gun.magnifier;
		return irons || (gun.reflex && !gun.reflex_clear);
	}

	float optic_power(float hip_fov_degrees, float level_fov_degrees)
	{
		constexpr float half_degree = 3.14159265f / 360.0f;
		if (!(hip_fov_degrees > 1.0f && hip_fov_degrees < 170.0f && level_fov_degrees > 0.5f && level_fov_degrees < 170.0f))
		{
			return 0.0f;
		}
		return std::tan(hip_fov_degrees * half_degree) / std::tan(level_fov_degrees * half_degree);
	}

	float level_power(const float* level_fov, int levels, int capacity, int selected)
	{
		if (!level_fov || selected <= 0 || selected >= levels || selected >= capacity)
		{
			return 0.0f;
		}
		const float power = optic_power(level_fov[0], level_fov[selected]);
		return power > 0.0f && power < min_optic_power ? 1.0f : power;
	}
}
