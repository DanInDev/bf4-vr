#pragma once

#include <string>
#include <vector>

#include "weapon/foregrip.hpp"
#include "weapon/optic_catalog.hpp"

// One entry point for every attachment a gun can carry (docs/tasks/attachments.md, A4). The game's kit decides what is
// mounted (the unlock tree weapon/sight_state reads); a part's record decides what it does in VR. An unlock name is
// U_<gun>_<part>; the part decides, so the same record serves every gun, the multiplayer case. Optics keep their records
// in weapon/optic_catalog, grips in weapon/foregrip; this joins them and adds the slots that have no record of their own.
// Engine-free; tests/attachment_kit_test.cpp.
namespace bfvr::weapon
{
	enum class attachment_slot : int
	{
		unknown = 0,     // a part no record knows: listed by read_kit so a census finds it
		optic = 1,       // the main sight: red dot, holo, scope, night vision, thermal
		secondary = 2,   // a second sight beside or behind it: the flip magnifier, canted iron sights
		underbarrel = 3, // a foregrip, a bipod, an underslung launcher or shotgun
		rail = 4,        // a light, a laser, both, a rangefinder
		muzzle = 5,      // suppressor, compensator, muzzle brake, flash suppressor: nothing in the hands
		barrel = 6,      // heavy barrel: nothing in the hands
	};

	enum class rail_kind : int
	{
		none = 0,
		light = 1,       // Flashlight, Tactical_Light
		laser = 2,       // GreenLaser, TargetPointer, TriBeam
		light_laser = 3, // PEQ15, PistolCombo: the toggle cycles laser, light, both
		rangefinder = 4, // Storm (the M82's)
	};

	enum class underbarrel_kind : int
	{
		none = 0,
		grip = 1,     // see foregrip_kind
		bipod = 2,
		launcher = 3, // 40mm_* (M320) and 12g_* (M26) underslung
	};

	struct attachment_info
	{
		attachment_slot slot{ attachment_slot::unknown };
		const optic_record* optic{};  // the optic's record (optic and the magnifier)
		bool canted{};                // CantedIronSights (secondary)
		foregrip_kind grip{ foregrip_kind::none };
		underbarrel_kind underbarrel{ underbarrel_kind::none };
		rail_kind rail{ rail_kind::none };
	};

	// One unlock name ("U_M416_Foregrip_Angled", "U_CBJ-MS_TargetPointer"). Case and punctuation do not matter.
	attachment_info classify_attachment(const char* unlock_name);
	const char* slot_name(attachment_slot slot);
	const char* rail_name(rail_kind kind);

	// What a gun carries, from every name in its unlock tree (the gun's own unlock among them is skipped: pass its name).
	struct attachment_kit
	{
		const optic_record* optic{};     // the main sight (null: iron sights)
		const optic_record* magnifier{}; // the flip magnifier
		bool canted{};
		foregrip_kind grip{ foregrip_kind::none };
		bool bipod{};
		bool launcher{};
		rail_kind rail{ rail_kind::none };
		bool muzzle{};
		bool heavy_barrel{};
		std::vector<std::string> unknown; // parts no record knows (a census lists them; nothing else uses them)
	};
	attachment_kit read_kit(const std::vector<std::string>& unlock_names, const char* weapon_name);
}
