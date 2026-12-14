// Checks the Sound page's test row (src/weapon/sound_test): every choice but "off" names a sound, mod or game, and the
// names map to the right cue or reload event.
#include <cstdio>
#include <string_view>

#include "weapon/sound_test.hpp"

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
}

int main()
{
	std::string_view rest = sound_test_choices;
	int named = 0;
	while (!rest.empty())
	{
		const std::size_t bar = rest.find('|');
		const std::string_view choice = rest.substr(0, bar);
		rest = bar == std::string_view::npos ? std::string_view() : rest.substr(bar + 1);
		const sound_test_pick pick = sound_test_parse(choice);
		if (choice == "off")
		{
			expect(pick.source == sound_source::none, "off plays nothing");
			continue;
		}
		++named;
		expect(pick.source != sound_source::none, "every other choice names a sound");
		expect(choice.rfind(pick.source == sound_source::mod ? "mod_" : "game_", 0) == 0, "the prefix names the source");
	}
	expect(named == 15, "15 sounds on the row");
	expect(sound_test_parse("mod_draw").mod_cue == cue::draw, "mod_draw is the draw cue");
	expect(sound_test_parse("mod_bolt_home").mod_cue == cue::bolt_home, "mod_bolt_home");
	expect(sound_test_parse("game_magazine_in").event == reload_event::magazine_in, "game_magazine_in");
	expect(sound_test_parse("game_lid_close").event == reload_event::lid_closed, "game_lid_close");
	expect(sound_test_parse("nonsense").source == sound_source::none, "an unknown name plays nothing");
	if (failures)
	{
		std::printf("%d failure(s)\n", failures);
		return 1;
	}
	std::printf("sound_test: all checks passed\n");
	return 0;
}
