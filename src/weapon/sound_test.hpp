#pragma once

#include <string_view>

#include "weapon/reload.hpp"
#include "weapon/reload_sounds.hpp"

// The Sound page's test row (owner 2026-12-14: "a page to test the enhanced sounds"): stepping the row to a sound plays
// it once, the mod's own (synthesised, or the WAV in bfvr_sounds for the gun in hand) or the game's own reload sound of
// the gun in hand, so the two can be heard side by side. Engine-free; tested by tests/sound_test_test.cpp.
namespace bfvr::weapon
{
	// The setting's choices, in the panel's order (settings_store and the catalog's labels use the same names).
	inline constexpr char sound_test_choices[] =
		"off|mod_draw|mod_knife|mod_cloth|mod_pin|mod_magazine_out|mod_magazine_in|mod_chamber|mod_bolt_back|mod_bolt_home"
		"|game_magazine_out|game_magazine_in|game_chambered|game_shell|game_lid_open|game_lid_close";

	enum class sound_source
	{
		none,
		mod,  // weapon/reload_sounds: a cue
		game, // weapon/game_reload_sounds: the gun's own reload sound for an event
	};

	struct sound_test_pick
	{
		sound_source source{ sound_source::none };
		cue mod_cue{ cue::cloth };
		reload_event event{ reload_event::none };
	};

	// "mod_magazine_in" -> the mod's magazine_in cue; "game_chambered" -> the game's sound for chambered; else none.
	sound_test_pick sound_test_parse(std::string_view choice);
}
