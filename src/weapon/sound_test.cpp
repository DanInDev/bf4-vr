#include "weapon/sound_test.hpp"

namespace bfvr::weapon
{
	sound_test_pick sound_test_parse(std::string_view choice)
	{
		struct mod_entry
		{
			std::string_view name;
			cue which;
		};
		constexpr mod_entry mods[] = {
			{ "mod_draw", cue::draw },
			{ "mod_knife", cue::knife },
			{ "mod_cloth", cue::cloth },
			{ "mod_pin", cue::pin },
			{ "mod_magazine_out", cue::magazine_out },
			{ "mod_magazine_in", cue::magazine_in },
			{ "mod_chamber", cue::chamber },
			{ "mod_bolt_back", cue::bolt_back },
			{ "mod_bolt_home", cue::bolt_home },
		};
		struct game_entry
		{
			std::string_view name;
			reload_event event;
		};
		constexpr game_entry games[] = {
			{ "game_magazine_out", reload_event::magazine_out },
			{ "game_magazine_in", reload_event::magazine_in },
			{ "game_chambered", reload_event::chambered },
			{ "game_shell", reload_event::shell_loaded },
			{ "game_lid_open", reload_event::lid_opened },
			{ "game_lid_close", reload_event::lid_closed },
		};
		sound_test_pick pick;
		for (const mod_entry& entry : mods)
		{
			if (entry.name == choice)
			{
				pick.source = sound_source::mod;
				pick.mod_cue = entry.which;
				return pick;
			}
		}
		for (const game_entry& entry : games)
		{
			if (entry.name == choice)
			{
				pick.source = sound_source::game;
				pick.event = entry.event;
				return pick;
			}
		}
		return pick;
	}
}
