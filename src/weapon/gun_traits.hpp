#pragma once

#include <cstddef>
#include <string_view>

// docs/tasks/all-weapons.md step 1: the five properties that describe how a gun loads and cycles, per crate gun, from
// the real guns checked against the game's data (docs/weapons.md, #81). The reload state machine reads feed, release
// and hold_open; zones will read bullpup; the trigger will read cycle. Engine-free; tested by tests/gun_traits_test.cpp.
namespace bfvr::weapon
{
	enum class feed
	{
		box,      // a box magazine pushed straight in
		rock,     // hooked at the front and rocked back (AK, M14, FAL, SVD)
		top,      // laid on top (P90)
		drum,     // a drum or a large box used like one
		belt,     // belt-fed: lid, box, belt (family H)
		tube,     // shell by shell into a tube (family F)
		cylinder, // a revolver (family J)
	};

	enum class release
	{
		button,   // a button or paddle frees the magazine
		none,     // the hand rocks it out (AK pattern), or pulls it out (P90, AK 5C: #98)
		lever,    // a lid or a latch (belt-fed, revolver)
	};

	enum class cycle
	{
		none,          // semi or automatic: nothing between shots
		pump,          // the fore-end back and forward after each shot
		bolt,          // a bolt action after each shot
		double_action, // a revolver's long trigger
	};

	struct gun_traits
	{
		std::string_view unlock;
		feed feed{ feed::box };
		release release{ release::button };
		bool hold_open{ true }; // the last shot locks the bolt back; the bolt catch closes it
		bool bullpup{};
		cycle cycle{ cycle::none };
		bool verified{};        // false: hold-open or release taken as the common case, not yet checked against the model
	};

	// The crate gun's traits; any other gun gets a box magazine with a button and hold-open (today's AR behaviour).
	gun_traits traits_for(std::string_view unlock_name);

	// The physical reload (state machine AR/AK) covers every crate gun's feed (2026-11-17): box, rock-in, top and drum
	// magazines, tubes shell by shell, belts (lid, box, belt) and the top-break revolver (frame, speedloader).
	bool physical_reload_covers(const gun_traits& traits);

	// A bolt action or a pump: after each shot the hand works the bolt or the fore-end before the next (all-weapons.md
	// family G, and the pump of a box-fed gun; tube pumps wait for family F).
	bool cycles_by_hand(const gun_traits& traits);

	// #157: how fast a magazine freed by its release leaves the well (m/s, before the gun's own motion): a light handgun
	// magazine drops clear quickly, a rifle box at the reference speed (1.0; 1.5 felt too fast, headset 2026-11-14), a
	// heavy drum or box slides out slowly.
	float magazine_eject_speed(const gun_traits& traits, bool handgun);

	// #136: the game's "no weapon" item (U_WeaponUnarmed, sections where the game takes the weapons away). It sits in a gun
	// slot with a magazine, but it is no gun: no reload, no gun hold, no slot captures.
	bool is_unarmed(std::string_view unlock_name);

	// The crate table, for tests and tools.
	std::size_t crate_gun_count();
	std::string_view crate_gun_at(std::size_t index);
}
