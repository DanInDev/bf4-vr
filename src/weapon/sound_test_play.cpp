#include "weapon/sound_test_play.hpp"

#include <string>

#include "common/log.hpp"
#include "weapon/game_reload_sounds.hpp"
#include "weapon/reload_sounds.hpp"
#include "weapon/sound_test.hpp"

namespace bfvr::weapon
{
	bool play_sound_test(const char* choice)
	{
		const sound_test_pick pick = sound_test_parse(choice ? choice : "");
		if (pick.source == sound_source::mod)
		{
			// The gun in hand's own WAV (bfvr_sounds\<folder>\<cue>.wav, cut from the game's files) when there is one.
			const std::string folder = game_reload_sounds_folder();
			play(pick.mod_cue, folder.c_str());
			log::write("sound test: %s (%s)", choice, has_file(pick.mod_cue, folder.c_str()) ? "a WAV from bfvr_sounds" : "synthesised");
			return true;
		}
		if (pick.source == sound_source::game)
		{
			const bool played = play_game_reload_sound(pick.event);
			log::write("sound test: %s (%s)", choice, played ? "the game's own, queued" : "no game sound for this gun or event");
			return played;
		}
		return false;
	}
}
