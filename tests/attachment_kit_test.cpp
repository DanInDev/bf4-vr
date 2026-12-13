// Checks weapon/attachment_kit (docs/tasks/attachments.md A4): every attachment of the M416 as Shanghai has them loaded
// (pipe `unlockfind U_M416_`, 2026-12-13, both unlock classes: 46 parts) falls in a slot, and a kit reads as the game's
// unlock tree gives it (the gun's own name among the parts).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "weapon/attachment_kit.hpp"

using namespace bfvr::weapon;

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

	attachment_slot slot_of(const char* name)
	{
		return classify_attachment(name).slot;
	}
}

int main()
{
	// Every M416 part the level has, by slot.
	const char* optics[] = { "U_M416_Coyotee", "U_M416_TruBrite", "U_M416_EOTech", "U_M416_ATN_Thor", "U_M416_CP1_Prismatic",
		"U_M416_Compact4X", "U_M416_IRNV", "U_M416_M145", "U_M416_PKA", "U_M416_PSO-1", "U_M416_ACOG", "U_M416_RX01",
		"U_M416_Kobra", "U_M416_PK-AS" };
	for (const char* name : optics)
	{
		if (slot_of(name) != attachment_slot::optic)
		{
			std::printf("  %s: %s\n", name, slot_name(slot_of(name)));
		}
		expect(slot_of(name) == attachment_slot::optic, "each M416 sight is an optic");
	}
	const char* launchers[] = { "U_M416_40mm_LVG", "U_M416_12g_Buck", "U_M416_40mm_SHG", "U_M416_12g_Flechette", "U_M416_12g_Frag",
		"U_M416_40mm_FLASH", "U_M416_12g_Slug", "U_M416_40mm_3GL", "U_M416_40mm_SMK", "U_M416_40mm_HE" };
	for (const char* name : launchers)
	{
		expect(classify_attachment(name).underbarrel == underbarrel_kind::launcher, "each underslung round is a launcher");
	}
	const char* muzzles[] = { "U_M416_Compensator", "U_M416_MuzzleBrake", "U_M416_Silencer", "U_M416_R-II_Silencer", "U_M416_PBS-4",
		"U_M416_Flash_Suppressor" };
	for (const char* name : muzzles)
	{
		expect(slot_of(name) == attachment_slot::muzzle, "each muzzle device");
	}
	expect(slot_of("U_M416_HeavyBarrel") == attachment_slot::barrel, "heavy barrel");
	expect(classify_attachment("U_M416_Bipod").underbarrel == underbarrel_kind::bipod, "bipod");
	expect(classify_attachment("U_M416_Bipod").grip == foregrip_kind::none, "a bipod is no grip");

	expect(classify_attachment("U_M416_Foregrip_Angled").grip == foregrip_kind::angled, "angled grip");
	expect(classify_attachment("U_M416_Foregrip_Potato").grip == foregrip_kind::stubby, "potato grip: the fist round the ball");
	expect(classify_attachment("U_M416_Foregrip_Stubby").grip == foregrip_kind::stubby, "stubby grip");
	for (const char* name : { "U_M416_Foregrip_Vertical", "U_M416_Foregrip_Folding", "U_M416_Foregrip_Ergo" })
	{
		expect(classify_attachment(name).grip == foregrip_kind::vertical, "vertical, folding, ergo: a post");
		expect(classify_attachment(name).underbarrel == underbarrel_kind::grip, "a grip under the barrel");
	}

	expect(classify_attachment("U_M416_Flashlight").rail == rail_kind::light, "flashlight");
	expect(classify_attachment("U_M416_Tactical_Light").rail == rail_kind::light, "tactical light");
	expect(classify_attachment("U_M416_GreenLaser").rail == rail_kind::laser, "green laser");
	expect(classify_attachment("U_M416_TargetPointer").rail == rail_kind::laser, "laser sight");
	expect(classify_attachment("U_P90_Targetpointer").rail == rail_kind::laser, "the P90 spells it Targetpointer");
	expect(classify_attachment("U_M416_TriBeam").rail == rail_kind::laser, "tri-beam");
	expect(classify_attachment("U_M416_PEQ15").rail == rail_kind::light_laser, "PEQ-15: laser and light");
	expect(classify_attachment("U_MP412REX_PistolCombo").rail == rail_kind::light_laser, "pistol combo");
	expect(classify_attachment("U_M82A3_SP_Storm").rail == rail_kind::rangefinder, "the M82's Storm rangefinder");

	const attachment_info magnifier = classify_attachment("U_M416_Magnifier");
	expect(magnifier.slot == attachment_slot::secondary && magnifier.optic && magnifier.optic->kind == optic_kind::magnifier, "magnifier");
	const attachment_info canted = classify_attachment("U_M416_CantedIronSights");
	expect(canted.slot == attachment_slot::secondary && canted.canted && !canted.optic, "canted iron sights");

	// Names whose gun part could fool a suffix match: the SCAR-H's ATN-Thor, the Scout's elite names, the SV-98's RX_01.
	expect(slot_of("U_SCAR-H_ATN-Thor") == attachment_slot::optic, "ATN-Thor with a dash");
	expect(slot_of("U_Scoutelite_Acog") == attachment_slot::optic, "Scout ACOG");
	expect(classify_attachment("U_CBJ-MS_Tactical_Light").rail == rail_kind::light, "a PDW's tactical light");
	expect(slot_of("") == attachment_slot::unknown && slot_of(nullptr) == attachment_slot::unknown, "no name");

	// A kit as the unlock tree gives it: the crate UMP-45 (RX01, heavy barrel, angled grip, the gun itself).
	const attachment_kit ump = read_kit({ "U_UMP45_RX01", "U_UMP45_HeavyBarrel", "U_UMP45_Foregrip_Angled", "U_UMP45" }, "U_UMP45");
	expect(ump.optic && ump.optic->kind == optic_kind::reflex, "UMP-45: a red dot");
	expect(ump.grip == foregrip_kind::angled && ump.heavy_barrel && !ump.muzzle && ump.rail == rail_kind::none, "UMP-45: grip and barrel");
	expect(ump.unknown.empty(), "UMP-45: every part known (the gun's own name skipped)");

	const attachment_kit cz = read_kit({ "U_CZ805_EOTech", "U_CZ805_Magnifier", "U_CZ805_PEQ15", "U_CZ805_Bipod", "U_CZ805_Silencer", "U_CZ805_Camo_X" },
		"U_CZ805");
	expect(cz.optic && cz.magnifier && cz.optic->kind == optic_kind::reflex, "CZ-805: holo and magnifier apart");
	expect(cz.rail == rail_kind::light_laser && cz.bipod && cz.muzzle && cz.grip == foregrip_kind::none, "CZ-805: rail, bipod, muzzle");
	expect(cz.unknown.size() == 1 && cz.unknown[0] == "U_CZ805_Camo_X", "an unknown part is listed, not guessed");

	const attachment_kit bare = read_kit({ "U_M416" }, "U_M416");
	expect(!bare.optic && !bare.magnifier && bare.grip == foregrip_kind::none && bare.unknown.empty(), "a bare gun: iron sights, nothing else");

	if (failures)
	{
		std::printf("%d failure(s)\n", failures);
		return 1;
	}
	std::printf("attachment_kit: ok\n");
	return 0;
}
