#include "weapon/optic_catalog.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace bfvr::weapon
{
	namespace
	{
		using k = optic_kind;
		constexpr known open = known::open, assumed = known::assumed, measured = known::measured;

		// Exit pupils are the class of the real optic (objective diameter / power, halved), never measured in the game: a
		// 3-4x combat optic ~8 mm across, a 3x magnifier ~7 mm, a 6-8x rifle scope ~5 mm, a 14x ~3 mm. Reflex sights have
		// no exit pupil (any eye behind the window sees the dot): 3 cm stands for "the window".
		// Eye relief (O4) is the real optic's too, where its exit pupil sits behind the eyepiece: an ACOG's 38 mm (TA31, 1.5 in),
		// a PSO-1's 68 mm, a 3x magnifier's ~70 mm (Aimpoint 3XMag), a rifle scope's 90-100 mm (100: the SRS 8x's rear lens
		// 10.5 cm ahead of its aim camera, 2026-12-14); the rest of the combat optics 60-70.
		// Eyepieces are the census's typical values (the eye render's first-person depth round the line, re/notes/weapon.md
		// "Eyepiece census"): the distance changes with the gun's mount by up to 4 cm, so the live finder
		// (stereo/eyepiece_finder) measures each gun's own and these stand only until it has.
		// clang-format off
		constexpr optic_record catalog[] = {
			{ "magnifier", "Magnifier", k::magnifier, 1.73f, measured, 1.73f, false, 0.38f, 0.0035f, 0.07f, 0.148f, 0.0145f, measured,
				"its own lens draws, 3 on the line (CZ-805 + EOTech, Shanghai); none found in the Prologue (AUG, 2026-12-04)", measured, false, open,
				"power: CZ-805 and AUG, Shanghai 2026-11-19 (#138); eyepiece: AK-12 housing in ADS, 14.8 cm ahead, rear opening 1.45 cm (2026-11-04)" },
			{ "pkas", "PK-AS", k::reflex, 1.0f, measured, 1.0f, false, 0.38f, 0.03f, 0, 0, 0, open,
				"a 6-index reticle quad among its blended draws", measured, false, open, "CZ-805, Shanghai 2026-11-19 (#137, #138); black at the hip" },
			{ "eotech", "EOTech", k::reflex, 1.0f, measured, 1.0f, true, 0.38f, 0.03f, 0, 0, 0, open,
				"150 @5991, 18 @6471 blended", measured, false, open, "CZ-805 and SCAR-H, Shanghai and Baku (#137, #138)" },
			{ "holo", "Holo", k::reflex, 1.0f, assumed, 0, true, 0.38f, 0.03f, 0, 0, 0, open, "", open, false, open, "" },
			{ "kobra", "Kobra", k::reflex, 1.0f, assumed, 0, false, 0.38f, 0.03f, 0, 0, 0, open, "", open, false, open, "name in Shanghai's unlocks (#165)" },
			{ "rx01", "RX01", k::reflex, 1.0f, assumed, 0, false, 0.38f, 0.03f, 0, 0, 0, open, "", open, false, open, "BF4's Reflex (RDS): the crate UMP-45's (2026-11-21)" },
			{ "rds", "RDS", k::reflex, 1.0f, assumed, 0, false, 0.38f, 0.03f, 0, 0, 0, open, "", open, false, open, "" },
			{ "reflex", "Reflex", k::reflex, 1.0f, assumed, 0, false, 0.38f, 0.03f, 0, 0, 0, open, "", open, false, open, "" },
			{ "coyote", "Coyotee", k::reflex, 1.0f, assumed, 0, false, 0.38f, 0.03f, 0, 0, 0, open, "", open, false, open, "BF4 spells it Coyotee (#165)" },
			{ "hd33", "HD-33", k::reflex, 1.0f, assumed, 0, false, 0.38f, 0.03f, 0, 0, 0, open, "", open, false, open, "" },
			{ "mini", "Mini", k::reflex, 1.0f, assumed, 0, false, 0.38f, 0.03f, 0, 0, 0, open, "", open, false, open, "" },
			{ "trubrite", "TruBrite", k::reflex, 1.0f, assumed, 0, false, 0.38f, 0.03f, 0, 0, 0, open, "", open, false, open, "the Armory's lists (2026-11-25)" },
			{ "acog", "ACOG", k::magnified, 4.0f, assumed, 2.74f, false, 0.38f, 0.004f, 0.038f, 0.112f, 0.0108f, measured,
				"a 30-index glass disc, lit and additive, 2-3 draws on the line", measured, false, open,
				"power: CZ-805 and AUG, Shanghai 2026-11-19 (#138); glass: CZ-805 (#137, #139); reticle: bars and chevron (2026-11-24); eyepiece: census, Prologue 2026-12-04 (M39 10.6, M16A4 11.2, AK-12 14.7 cm)" },
			{ "pso", "PSO-1", k::magnified, 4.0f, assumed, 0, false, 0.38f, 0.003f, 0.068f, 0.152f, 0.0159f, measured, "", open, false, open,
				"reticle: rangefinder and chevron (SV-98, Shanghai 2026-11-24); eyepiece: census, M39, Prologue 2026-12-04" },
			{ "pka", "PKA", k::magnified, 3.4f, assumed, 0, false, 0.38f, 0.004f, 0.06f, 0.195f, 0.0155f, measured, "28 pixels on the line (Type 88)", measured, false, open,
				"Type 88, Shanghai 2026-11-25 and Prologue 2026-12-04 (the stray tests); eyepiece: census, Prologue 2026-12-04 (M39 18.6, AK-12 20.5-20.8 cm)" },
			{ "prisma", "CP1_Prismatic", k::magnified, 3.4f, assumed, 0, false, 0.38f, 0.004f, 0.07f, 0.146f, 0.014f, measured, "", open, false, open,
				"eyepiece: census, M39, Prologue 2026-12-04 (13.9-15.4 cm)" },
			{ "m145", "M145", k::magnified, 3.4f, assumed, 0, false, 0.38f, 0.004f, 0.07f, 0.20f, 0.016f, measured, "", open, false, measured,
				"eyepiece: census, Prologue 2026-12-04 (M39 18.7, AK-12 21.5 cm)" },
			{ "jgm4", "JGM-4", k::magnified, 4.0f, assumed, 0, false, 0.38f, 0.004f, 0.06f, 0, 0, open, "", open, false, open, "" },
			{ "compact4x", "Compact4X", k::magnified, 4.0f, assumed, 0, false, 0.38f, 0.004f, 0.038f, 0.109f, 0.0105f, measured, "", open, false, open,
				"#165: both spellings; eyepiece: census, M39, Prologue 2026-12-04" },
			{ "pks", "PKS-07", k::magnified, 7.0f, assumed, 0, false, 0.38f, 0.0021f, 0.068f, 0, 0, open, "", open, true, measured,
				"SV-98, Shanghai 2026-11-25 (#165): chevrons and scale in the eyepiece" },
			{ "cl6x", "CL6X", k::magnified, 6.0f, assumed, 4.08f, false, 0.38f, 0.0025f, 0.10f, 0.211f, 0.0182f, measured, "", open, true, measured,
				"power: SRS, Shanghai 2026-11-19 (#138); eyepiece: the finder on the game's aim line, M40A5, Prologue 2026-12-04; zoom card: M40A5" },
			{ "visionking", "VisionKing", k::magnified, 8.0f, assumed, 0, false, 0.38f, 0.0025f, 0.10f, 0, 0, open, "", open, true, measured, "" },
			{ "variablezoom", "VariableZoom", k::magnified, 8.0f, assumed, 0, false, 0.38f, 0.0025f, 0.10f, 0, 0, open, "", open, false, open, "O6: more than one power" },
			{ "hunter", "Hunter", k::magnified, 6.0f, assumed, 0, false, 0.38f, 0.0025f, 0.10f, 0, 0, open, "", open, true, assumed, "" },
			{ "ballistic", "Ballistic_Scope", k::magnified, 14.0f, assumed, 0, false, 0.38f, 0.0015f, 0.10f, 0, 0, open, "", open, true, measured,
				"reticle: fine crosshair (SRS, Shanghai 2026-11-24)" },
			{ "scope", "Rifle_Scope", k::magnified, 6.0f, assumed, 5.45f, false, 0.38f, 0.0025f, 0.10f, 0, 0, open,
				"hip model: closed eyepiece, 3 lens draws ahead of it, none on the line (virtual eyepiece)", measured, true, measured,
				"SRS, Shanghai 2026-11-19 (#138, #139); reticle: mil-dot crosshair (2026-11-24)" },
			// O6 (#166): night vision and thermal in the eyepiece only. Magnified sights to the mod (their picture in their own
			// glass, no game aim: that turned the whole view green and hid the gun), shown at their power even at 1x.
			{ "irnv", "IRNV", k::magnified, 1.0f, measured, 1.0f, false, 0.38f, 0.004f, 0.05f, 0, 0, open, "a 6-index additive quad", measured, true, measured,
				"CZ-805, Shanghai (#137, #165): the game's aim turns the whole view green; zoom card: CZ-805, M416, SRS, Shanghai 2026-12-14",
				optic_vision::night },
			{ "atnthor", "ATN_Thor", k::magnified, 2.0f, assumed, 1.75f, false, 0.38f, 0.004f, 0.05f, 0, 0, open, "", open, true, measured,
				"thermal; also spelled ATN-Thor (#165); 2x is BF4's FLIR; zoom data: M416, Prologue 2026-12-04 (#166); zoom card: CZ-805, SRS,"
				" Shanghai 2026-12-14", optic_vision::thermal },
		};
		// clang-format on

		void part_of(const char* from, char (&out)[32])
		{
			std::size_t n = 0;
			for (const char* c = from; *c && *c != '_' && n + 1 < sizeof(out); ++c)
			{
				if (std::isalnum(static_cast<unsigned char>(*c)))
				{
					out[n++] = static_cast<char>(std::tolower(static_cast<unsigned char>(*c)));
				}
			}
			out[n] = 0;
		}

		const optic_record* match(const char* part)
		{
			for (const optic_record& r : catalog)
			{
				if (std::strncmp(part, r.key, std::strlen(r.key)) == 0)
				{
					return &r;
				}
			}
			return nullptr;
		}
	}

	const optic_record* optic_catalog(std::size_t& count)
	{
		count = sizeof(catalog) / sizeof(catalog[0]);
		return catalog;
	}

	const optic_record* find_optic(const char* unlock_name)
	{
		if (!unlock_name || !unlock_name[0])
		{
			return nullptr;
		}
		// The part after the last underscore; for "..._Ballistic_Scope" / "..._Rifle_Scope" the part before it names the
		// scope ("ballistic"), the generic "scope" row the fallback. "ATN_Thor": the two parts together.
		const char* last = std::strrchr(unlock_name, '_');
		char suffix[32]{};
		part_of(last ? last + 1 : unlock_name, suffix);
		const optic_record* found = nullptr;
		if (last && last != unlock_name)
		{
			const char* before = last - 1;
			while (before > unlock_name && *(before - 1) != '_')
			{
				--before;
			}
			char previous[32]{};
			part_of(before, previous);
			if (before != unlock_name && std::strcmp(suffix, "scope") == 0)
			{
				found = match(previous);
			}
			if (!found && before != unlock_name && std::strcmp(previous, "atn") == 0 && std::strcmp(suffix, "thor") == 0)
			{
				found = optic_by_key("atnthor");
			}
			if (!found && before != unlock_name && !match(suffix))
			{
				// "RX_01" (the A-91's and G36C's spelling of the RX01, attachment survey 2026-12-14): the two parts joined.
				char joined[64]{};
				std::snprintf(joined, sizeof(joined), "%s%s", previous, suffix);
				found = match(joined);
			}
		}
		return found ? found : match(suffix);
	}

	namespace
	{
		// The rear lens of a gun's own optic where it differs from the optic's typical one: the distance belongs to the gun
		// (where its aim camera sits). Measured by parallax (the eye 1.5 cm beside the line: the picture stays centred in
		// the housing's ring only at the lens's depth) and the hip model's silhouette from two eye distances.
		struct gun_eyepiece
		{
			const char* weapon;
			const char* optic_key;
			float distance;
			float radius;
		};
		constexpr gun_eyepiece gun_eyepieces[] = {
			// Shanghai 2026-12-14 (owner: "placed very much ahead of the scope"): 10.5 cm ahead of the aim camera, housing
			// 2.0 cm; the stand-in's 14.8 put the picture 4-5 cm in front of the glass. The M98B's and SV-98's fit the stand-in.
			{ "U_SRS", "scope", 0.10f, 0.016f },
		};
	}

	float reticle_window_for(const optic_record* record)
	{
		// Measured on the M416 (Shanghai 2026-12-14, rings every 5 mm at the window's plane): the EOTech's window 10 x 13 mm
		// around the line, the RX01's 10-11 mm. A little more than the window: the housing covers the rest, and the quad's
		// stray part beside the housing lay beyond 15 mm. A scope's opening is its eyepiece (eye_pass: optic_eyepiece_now).
		if (!record || record->kind != optic_kind::reflex)
		{
			return 0.0f;
		}
		const bool holo = std::strcmp(record->key, "eotech") == 0 || std::strcmp(record->key, "holo") == 0;
		return holo ? 0.014f : 0.012f;
	}

	eyepiece_place eyepiece_for(const optic_record* record, const char* weapon)
	{
		constexpr float stand_in_distance = 0.148f, stand_in_radius = 0.02f;
		if (record && weapon)
		{
			for (const gun_eyepiece& g : gun_eyepieces)
			{
				if (std::strcmp(g.weapon, weapon) == 0 && std::strcmp(g.optic_key, record->key) == 0)
				{
					return { g.distance, g.radius, true };
				}
			}
		}
		if (record && record->eyepiece_known != known::open && record->eyepiece > 0.0f && record->eyepiece_radius > 0.0f)
		{
			return { record->eyepiece, record->eyepiece_radius, true };
		}
		return { stand_in_distance, stand_in_radius, false };
	}

	const optic_record* optic_by_key(const char* key)
	{
		if (!key)
		{
			return nullptr;
		}
		for (const optic_record& r : catalog)
		{
			if (std::strcmp(r.key, key) == 0)
			{
				return &r;
			}
		}
		return nullptr;
	}
}
