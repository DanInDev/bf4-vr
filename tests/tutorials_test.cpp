// Checks the tutorials (src/ui/tutorials, #142): every entry is complete and its pop-up fits the notice quad, the seen
// file remembers ids, and a trigger's pop-up shows once.
#include <algorithm>
#include <cstdio>
#include <set>
#include <string>

#include "ui/tutorials.hpp"

using namespace bfvr::ui;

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

	void test_catalog()
	{
		std::set<std::string> ids;
		bool driving = false;
		for (const tutorials::entry& entry : tutorials::all())
		{
			expect(!entry.id.empty() && !entry.title.empty() && !entry.text.empty(), "every tutorial has an id, a title and a text");
			expect(ids.insert(std::string(entry.id)).second, "ids are unique (the seen file keys on them)");
			expect(entry.id.find('\n') == std::string_view::npos && entry.id.find(' ') == std::string_view::npos, "an id is one word");
			// The notice quad holds two lines of about 50 characters.
			std::size_t lines = 1, longest = 0, current = 0;
			for (const char c : entry.pop_up)
			{
				if (c == '\n')
				{
					++lines;
					current = 0;
				}
				else
				{
					longest = std::max(longest, ++current);
				}
			}
			expect(lines <= 2 && longest <= 52, "a pop-up is at most two lines of 52 characters");
			expect(entry.when == tutorials::trigger::none || !entry.pop_up.empty(), "a tutorial with a trigger has a pop-up");
			expect(entry.text.size() <= 420, "a Help text stays short (at most 7 panel lines)");
			driving = driving || (entry.when == tutorials::trigger::vehicle && entry.id == "driving");
			expect(tutorials::find(entry.id) == &entry, "find returns the entry");
		}
		expect(driving, "the first vehicle shows the driving tutorial");
		expect(tutorials::find("nothing") == nullptr, "an unknown id is not found");
	}

	void test_seen_file()
	{
		std::string file;
		expect(!tutorials::seen(file, "driving"), "nothing seen in an empty file");
		file = tutorials::with_seen(file, "driving");
		expect(file == "driving\n", "the seen file gets the id on its own line");
		expect(tutorials::seen(file, "driving") && !tutorials::seen(file, "drive"), "a seen id is found, a prefix is not");
		expect(tutorials::with_seen(file, "driving") == file, "marking it seen twice changes nothing");
		file = tutorials::with_seen("panel", "driving");
		expect(file == "panel\ndriving\n", "a last line without a line break gets one first");
		expect(tutorials::seen("panel\r\ndriving\r\n", "panel") && tutorials::seen("panel\r\ndriving\r\n", "driving"), "Windows line ends read too");
	}

	void test_due()
	{
		const tutorials::entry* first = tutorials::due(tutorials::trigger::vehicle, "", true);
		expect(first && first->id == "driving", "the first vehicle: the driving pop-up is due");
		expect(!tutorials::due(tutorials::trigger::vehicle, "driving\n", true), "seen once: not again");
		expect(!tutorials::due(tutorials::trigger::vehicle, "", false), "pop-ups off: none");
		expect(!tutorials::due(tutorials::trigger::none, "", true), "no trigger: none");
	}
}

int main()
{
	test_catalog();
	test_seen_file();
	test_due();
	if (failures)
	{
		std::printf("%d failure(s)\n", failures);
		return 1;
	}
	std::printf("tutorials: all checks passed\n");
	return 0;
}
