// Checks the Armory's attachment table (src/weapon/armory): every key of the panel's choices exists, the irregular
// unlock names resolve (U_Mk11_ACOG, U_SV98_RX_01, U_QBS09_PEQ_15), the PK-AS is not the PKA, a gun's kit skips what
// it lacks, and the panel filter offers only what the picked gun (or, for keep, the gun in hand) has.
#include <cstdio>
#include <string>
#include <string_view>

#include "weapon/armory.hpp"
#include "weapon/crate_guns.hpp"
#include "weapon/optics.hpp"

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

	template <typename F>
	void each_value(std::string_view list, F&& f)
	{
		while (!list.empty())
		{
			const std::size_t bar = list.find('|');
			const std::string_view item = list.substr(0, bar);
			f(item.substr(0, item.find('=')));
			list = bar == std::string_view::npos ? std::string_view{} : list.substr(bar + 1);
		}
	}
}

int main()
{
	// Every value has a readable name, the same set in both strings, and a part.
	const auto same_set = [](std::string_view values, std::string_view choices) {
		std::string a, b;
		each_value(values, [&](std::string_view v) { a += std::string(v) + ","; });
		each_value(choices, [&](std::string_view v) { b += std::string(v) + ","; });
		return a == b;
	};
	expect(same_set(armory::scope_values, armory::scope_choices), "scope values and names in the same order");
	expect(same_set(armory::magnifier_values, armory::magnifier_choices), "magnifier values and names");
	expect(same_set(armory::accessory_values, armory::accessory_choices), "accessory values and names");
	const auto check_part = [](std::string_view values, armory::part wanted, const char* what) {
		each_value(values, [&](std::string_view key) {
			armory::part found{};
			if (key != "none")
			{
				expect(armory::part_of(key, found) && found == wanted, what);
			}
		});
	};
	check_part(armory::scope_values, armory::part::scope, "every scope key is a scope");
	check_part(armory::magnifier_values, armory::part::magnifier, "the magnifier key");
	check_part(armory::accessory_values, armory::part::accessory, "every accessory key is an accessory");

	// The 51 crate guns are all in the table.
	int known = 0;
	each_value(crate::values, [&](std::string_view gun) { known += gun != "keep" && armory::known_gun(gun) ? 1 : 0; });
	expect(known == crate::gun_count, "all 51 crate guns in the table");

	// Irregular names.
	expect(armory::attachment_id("U_MK11", "acog") == "U_Mk11_ACOG", "MK11's attachments are U_Mk11_");
	expect(armory::attachment_id("U_SV98", "rx01") == "U_SV98_RX_01", "SV-98's RX_01");
	expect(armory::attachment_id("U_SV98", "rifle") == "U_SV98_Rifle_scope", "SV-98's Rifle_scope");
	expect(armory::attachment_id("U_SV98", "ballistic") == "U_SV98_Ballistic_scope", "SV-98's Ballistic_scope");
	expect(armory::attachment_id("U_QBS09_SP", "peq15") == "U_QBS09_PEQ_15", "QBS-09's PEQ_15");
	expect(armory::attachment_id("U_FAMAS", "thor") == "U_FAMAS_ATN-Thor", "FAMAS's ATN-Thor");
	expect(armory::attachment_id("U_SCAR-H", "acog") == "U_SCAR-H_Acog", "SCAR-H's Acog, not the SCAR-H SV's");
	expect(armory::attachment_id("U_Scout", "holo") == "U_Scoutelite_EOTech", "the Scout's are U_Scoutelite_");
	expect(armory::attachment_id("U_M82A3_SP", "rangefinder") == "U_M82A3_SP_Storm", "M82A3's SP_Storm");
	expect(armory::attachment_id("U_M416", "pka") == "U_M416_PKA" && armory::attachment_id("U_M416", "pkas") == "U_M416_PK-AS", "PKA and PK-AS apart");
	expect(armory::attachment_id("U_M416", "laser") == "U_M416_TargetPointer", "laser sight");
	expect(armory::attachment_id("U_AK12", "pkas").empty(), "the AK-12 has no loose PK-AS in Shanghai");
	expect(armory::attachment_id("U_SPAS12", "acog").empty() && armory::known_gun("U_SPAS12"), "SPAS-12: a crate gun without loose attachments");
	expect(armory::attachment_id("U_M416", "none").empty(), "none is no attachment");

	// A kit skips what the gun lacks.
	const auto kit = armory::kit("U_MP412Rex", "acog", "magnifier", "combo");
	expect(kit.size() == 1 && kit[0] == "U_MP412REX_PistolCombo", "the Rex takes only its accessory");
	expect(armory::kit("U_AUG_unknown", "acog", "none", "none").empty(), "an unknown gun gets nothing");

	// Every attachment of every gun maps to a key of its part, and every scope key the optic table knows.
	each_value(armory::scope_values, [](std::string_view key) {
		if (key == "none")
		{
			return;
		}
		const std::string id = armory::attachment_id("U_SRS", key).empty() ? armory::attachment_id("U_CZ805", key) : armory::attachment_id("U_SRS", key);
		expect(!id.empty(), "each scope key exists on the SRS or the CZ-805");
		if (!id.empty())
		{
			expect(classify_optic(id.c_str()).kind != optic_kind::none, "the optic table knows each Armory scope (else the game's aim hides the gun)");
		}
	});

	// The panel filter.
	expect(armory::gun_row_of("crate_primary_scope") == "crate_primary" && armory::gun_row_of("crate_secondary_accessory") == "crate_secondary", "rows");
	expect(armory::gun_row_of("crate_primary").empty() && armory::gun_row_of("crate_primary_muzzle").empty(), "not an attachment row");
	expect(armory::gun_row_of("crate_secondary_grip") == "crate_secondary", "the grip row");
	expect(armory::attachment_id("U_M416", "angled") == "U_M416_Foregrip_Angled" && armory::attachment_id("U_M416", "potato") == "U_M416_Foregrip_Potato",
		"the M416's grips");
	expect(armory::attachment_id("U_M416", "stubby") == "U_M416_Foregrip_Stubby", "stubby and potato apart");
	expect(armory::choice_allowed("crate_primary_grip", "angled", "U_M416", ""), "the M416 offers its angled grip");
	expect(!armory::choice_allowed("crate_primary_grip", "angled", "U_SV98", ""), "the SV-98 has none");
	const auto gripped = armory::kit("U_M416", "acog", "none", "laser", "vertical");
	expect(gripped.size() == 3 && gripped[2] == "U_M416_Foregrip_Vertical", "the grip goes with the kit");
	{
		armory::part slot{};
		expect(armory::part_of("ergo", slot) && slot == armory::part::grip, "ergo is a grip");
	}
	expect(armory::choice_allowed("crate_primary_scope", "pks07", "U_SV98", ""), "the SV-98 offers its PKS-07");
	expect(!armory::choice_allowed("crate_primary_scope", "pks07", "U_M416", ""), "the M416 does not");
	expect(armory::choice_allowed("crate_primary_scope", "none", "U_SPAS12", ""), "none always");
	expect(armory::choice_allowed("crate_primary_scope", "acog", "keep", "U_M416"), "keep: the gun in hand");
	expect(!armory::choice_allowed("crate_primary_magnifier", "magnifier", "keep", "U_SRS"), "keep: the SRS has no magnifier");
	expect(armory::choice_allowed("crate_primary_scope", "acog", "keep", ""), "keep with nothing known in hand: all offered");
	expect(armory::choice_allowed("view_crop_h", "x", "", ""), "other settings untouched");

	if (failures == 0)
	{
		std::printf("armory: all passed\n");
	}
	return failures == 0 ? 0 : 1;
}
