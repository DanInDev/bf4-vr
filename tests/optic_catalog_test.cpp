// Checks weapon/optic_catalog (O1): one record per optic, found from any gun's unlock name, every record usable by the
// optic model and honest about what is measured.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "weapon/optic_catalog.hpp"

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

	bool is(const char* unlock, const char* key)
	{
		const optic_record* r = find_optic(unlock);
		return r && std::strcmp(r->key, key) == 0;
	}
}

int main()
{
	// The same optic on different guns is one record (the multiplayer case).
	expect(find_optic("U_CZ805_ACOG") == find_optic("U_SteyrAug_ACOG") && is("U_M16A4_ACOG", "acog"), "every gun's ACOG is the one record");
	expect(is("U_AK12_PK-AS", "pkas") && is("U_Type88_PKA", "pka"), "PK-AS (red dot) and PKA (3.4x) are different records");
	expect(is("U_CS-LR4_Ballistic_Scope", "ballistic") && is("U_SRS_Rifle_Scope", "scope") && is("U_M200_RIfle_Scope", "scope"), "scopes by the part before _Scope");
	expect(is("U_A91_RX_01", "rx01") && is("U_G36C_RX_01", "rx01") && is("U_UMP45_RX01", "rx01"), "RX01 in both spellings (survey 2026-12-14)");
	expect(is("U_CZ805_ATN_Thor", "atnthor") && is("U_CZ805_ATN-Thor", "atnthor") && is("U_CZ805_IRNV", "irnv"), "night vision and thermal have records");
	// #166: their picture in their own glass (no game aim), with its look; every other optic shows the day picture.
	expect(find_optic("U_CZ805_IRNV")->kind == optic_kind::magnified && find_optic("U_CZ805_IRNV")->vision == optic_vision::night, "IRNV: night vision in its glass");
	expect(find_optic("U_CZ805_ATN-Thor")->kind == optic_kind::magnified && find_optic("U_CZ805_ATN-Thor")->vision == optic_vision::thermal, "ATN Thor: thermal in its glass");
	expect(find_optic("U_CZ805_ACOG")->vision == optic_vision::day && find_optic("U_SRS_Rifle_Scope")->vision == optic_vision::day, "day optics stay day");
	// 2026-12-14: their zoom models are black cards round the eyepiece (CZ-805, M416, SRS): the hip model is drawn instead.
	expect(find_optic("U_SRS_IRNV")->zoom_card && find_optic("U_M416_ATN_Thor")->zoom_card && find_optic("U_SRS_VisionKing")->zoom_card
			&& !find_optic("U_CZ805_ACOG")->zoom_card,
		"night vision, thermal and rifle scopes draw their hip model");
	// #185: a red dot's or holo's reticle only through its window (a scope's through its eyepiece: no window here).
	expect(reticle_window_for(find_optic("U_M416_EOTech")) == 0.014f && reticle_window_for(find_optic("U_M416_RX01")) == 0.012f,
		"the holo's and the red dot's window");
	expect(reticle_window_for(find_optic("U_M416_ACOG")) == 0.0f && reticle_window_for(nullptr) == 0.0f, "a scope or none: no window");
	// The picture's eyepiece (owner 2026-12-14: "placed very much ahead of the scope"): the gun's own where measured, the
	// optic's when the catalog knows it, else the 14.8 cm stand-in (which fits the M98B's 8x, the SV-98's VisionKing, the IRNV).
	const eyepiece_place acog = eyepiece_for(find_optic("U_M39EBR_Acog"), "U_M39EBR");
	expect(acog.known && acog.distance == find_optic("U_M39EBR_Acog")->eyepiece, "a catalog eyepiece stays");
	const eyepiece_place srs = eyepiece_for(find_optic("U_SRS_Rifle_Scope"), "U_SRS");
	expect(srs.known && srs.distance == 0.10f && srs.radius == 0.016f, "the SRS 8x's own rear lens, 10 cm ahead of its aim camera");
	const eyepiece_place m98 = eyepiece_for(find_optic("U_M98B_Rifle_Scope"), "U_M98B");
	expect(!m98.known && m98.distance == 0.148f && m98.radius == 0.02f, "the M98B's 8x: the stand-in");
	expect(eyepiece_for(find_optic("U_CZ805_IRNV"), "U_CZ805").distance == 0.148f && eyepiece_for(nullptr, "U_SRS").distance == 0.148f
			&& eyepiece_for(find_optic("U_SRS_Rifle_Scope"), nullptr).distance == 0.148f,
		"the IRNV, no optic, no gun name: the stand-in");
	expect(find_optic("U_AK12_Foregrip_Folding") == nullptr && find_optic("U_AK12") == nullptr && find_optic(nullptr) == nullptr && find_optic("") == nullptr,
		"grips, bare guns and no name are no optic");
	expect(optic_by_key("magnifier") && optic_by_key("magnifier")->kind == optic_kind::magnifier && optic_by_key("nothing") == nullptr, "by key");

	std::size_t count = 0;
	const optic_record* all = optic_catalog(count);
	expect(count >= 25, "the catalog holds every optic name seen in the campaign (#165)");
	for (std::size_t i = 0; i < count; ++i)
	{
		const optic_record& r = all[i];
		expect(r.key && r.key[0] && r.name && r.name[0], "a key and a name");
		expect(r.field > 0.1f && r.field < 1.0f && r.exit_pupil > 0.0005f && r.exit_pupil <= 0.03f, "the optic model's numbers are usable");
		expect(r.power >= 1.0f && (r.kind != optic_kind::magnified || r.power > 1.25f || r.vision != optic_vision::day), "a magnified optic magnifies (a night-vision sight may be 1x)");
		expect(r.sp_power == 0.0f || r.sp_power >= 1.0f, "a measured power is a power");
		expect((r.eyepiece == 0.0f) == (r.eyepiece_known == known::open), "an eyepiece is given exactly when it is known");
		// O4: every magnifying optic has its real eye relief (30-100 mm), and it is inside the census's eyepiece distance.
		const bool magnifying = r.kind == optic_kind::magnified || r.kind == optic_kind::magnifier;
		expect(!magnifying || (r.eye_relief >= 0.03f && r.eye_relief <= 0.1f), "a magnifying optic has its eye relief");
		expect(magnifying || r.eye_relief == 0.0f, "an optic without an exit pupil has no eye relief");
		expect(r.eyepiece == 0.0f || r.eye_relief < r.eyepiece, "the exit pupil lies ahead of the game's eye point");
		expect(r.glass_known == known::open || (r.glass && r.glass[0]), "a known glass says how it is seen");
		expect(r.power_known != known::measured || (r.evidence && r.evidence[0]), "a measurement names its evidence");
		// A later record must not be shadowed by an earlier key that is its prefix ("pka" after "pkas" is fine, the reverse is not).
		for (std::size_t j = 0; j < i; ++j)
		{
			expect(std::strncmp(r.key, all[j].key, std::strlen(all[j].key)) != 0 || std::strcmp(all[j].key, "scope") == 0, "no record hides a later one");
		}
	}

	if (failures == 0)
	{
		std::printf("optic_catalog: all checks passed\n");
	}
	return failures == 0 ? 0 : 1;
}
