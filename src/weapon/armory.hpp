#pragma once

#include <string>
#include <string_view>
#include <vector>

// The Armory's attachments (#80 follow-up, owner 2026-11-25): pick a crate gun on the panel, then its scope, flip
// magnifier, accessory and grip, each from what that gun really has. The table is every crate gun's attachment unlocks
// as Shanghai has them loaded (pipe `unlockfind`: optics and accessories 2026-11-25; grips 2026-12-13, once the search
// took in the UnlockAsset class they are; muzzles and barrels left out, they change nothing in the hands). The names
// are not regular ("U_Mk11_ACOG" for U_MK11, "U_SV98_RX_01", "U_SCAR-H_Acog"), so the table keeps the exact ids
// and the panel works with one key per attachment. Engine-free; tested by tests/armory_test.cpp.
namespace bfvr::weapon::armory
{
	enum class part
	{
		scope,
		magnifier,
		accessory,
		grip,
	};

	// Setting values (the panel rows crate_<slot>_scope / _magnifier / _accessory / _grip) and their readable names.
	inline constexpr const char* scope_values = "none|rx01|coyote|kobra|pkas|holo|trubrite|cp1|m145|pka|acog|pso1|compact4x|cl6x|visionking|variable|rifle|pks07|ballistic|irnv|thor";
	inline constexpr const char* scope_choices = "none=None|rx01=Reflex RDS (RX01)|coyote=Coyote|kobra=Kobra|pkas=PK-AS|holo=Holo (EOTech)|trubrite=TruBrite"
		"|cp1=Prisma (CP1)|m145=M145|pka=PKA|acog=ACOG|pso1=PSO-1|compact4x=Compact 4x|cl6x=CL6X|visionking=Vision King|variable=Variable zoom"
		"|rifle=Rifle scope|pks07=PKS-07|ballistic=Ballistic|irnv=IRNV night vision|thor=FLIR (ATN Thor)";
	inline constexpr const char* magnifier_values = "none|magnifier";
	inline constexpr const char* magnifier_choices = "none=None|magnifier=Flip magnifier";
	inline constexpr const char* accessory_values = "none|laser|greenlaser|flashlight|tribeam|peq15|combo|canted|rangefinder";
	inline constexpr const char* accessory_choices = "none=None|laser=Laser sight|greenlaser=Green laser|flashlight=Flashlight|tribeam=Tri-beam laser"
		"|peq15=Laser and light (PEQ-15)|combo=Laser and light combo|canted=Canted iron sights|rangefinder=Rangefinder (Storm)";
	inline constexpr const char* grip_values = "none|vertical|angled|folding|stubby|potato|ergo|bipod";
	inline constexpr const char* grip_choices = "none=None|vertical=Vertical grip|angled=Angled grip|folding=Folding grip|stubby=Stubby grip"
		"|potato=Potato grip|ergo=Ergo grip|bipod=Bipod";

	// Lowercase letters and digits only ("PK-AS" -> "pkas").
	std::string normalized(std::string_view text);
	// The part a key belongs to; false for an unknown key or "none".
	bool part_of(std::string_view key, part& out);
	// The exact attachment unlock id of this gun for the key ("U_Mk11_ACOG" for U_MK11 + acog), or empty when the gun
	// has none (or "none").
	std::string attachment_id(std::string_view gun, std::string_view key);
	// The gun is in the table (a crate gun).
	bool known_gun(std::string_view gun);
	// The ids to give with the gun, skipping what it does not have.
	std::vector<std::string> kit(std::string_view gun, std::string_view scope, std::string_view magnifier, std::string_view accessory,
		std::string_view grip = "none");

	// The panel's filter for an attachment row (crate_primary_scope ...): the value fits the gun picked in that slot's
	// row (crate_primary), or for "keep" the gun in hand. "none" always fits; so does everything when the gun is not
	// known (no list to judge by). Other settings: true.
	bool choice_allowed(std::string_view setting, std::string_view value, std::string_view picked_gun, std::string_view gun_in_hand);
	// "crate_primary" for "crate_primary_scope" (empty for any other setting).
	std::string_view gun_row_of(std::string_view setting);
}
