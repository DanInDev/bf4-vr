#pragma once

#include <span>
#include <string>
#include <string_view>

// In-VR tutorials (#142): short how-tos on the panel's Help page, some also shown once as a pop-up on the notice quad the
// first time they apply (the first vehicle). The panel's own opener hint shows after every level load (menu_hint).
// Tutorials are data: adding one when a feature lands is one entry here. Which pop-ups were seen is kept in a small file
// beside bfvr.ini (ui/vr_panel), one id per line. Engine-free; tests/tutorials_test.cpp.
namespace bfvr::ui::tutorials
{
	enum class trigger
	{
		none,    // only on the Help page
		vehicle, // the first time the player drives or rides a vehicle
	};

	struct entry
	{
		std::string_view id;     // stable: it is what the seen file remembers
		std::string_view title;
		std::string_view pop_up; // two short lines at most (the notice quad), empty for none
		std::string_view text;   // the Help page's how-to
		trigger when{ trigger::none };
	};

	// In Help page order.
	std::span<const entry> all();
	const entry* find(std::string_view id);

	// The seen file: ids, one per line (blank lines and unknown ids are kept harmlessly).
	bool seen(std::string_view file, std::string_view id);
	std::string with_seen(std::string_view file, std::string_view id);

	// The pop-up due for this trigger: the first entry for it not seen yet, with pop-ups on; nullptr for none.
	const entry* due(trigger when, std::string_view file, bool pop_ups_on);
}
