#pragma once

#include <span>
#include <string>
#include <string_view>

// How each live setting is presented to players: its page, section, a plain-language name, one
// short line under it, and readable names for its choices. Shared by the in-VR panel and the
// launcher, so both show the same thing. Engine-free; tested by tests/settings_panel_test.cpp.
namespace bfvr::settings
{
	struct presentation
	{
		std::string_view name;    // the setting (ini key)
		std::string_view page;    // View, Body, Weapon, HUD, Controls
		std::string_view section; // heading within the page
		std::string_view label;   // a short name, sentence case
		std::string_view summary; // one short line under the name
		std::string_view choices; // "value=Label|value=Label" in display order; empty: the values as they are
		bool advanced{};          // shown on the Advanced page, under its page's name
		bool startup{};           // read when the game starts (settings::startup_definitions): launcher only
	};

	// In display order within each page and section.
	std::span<const presentation> catalog();
	const presentation* presentation_of(std::string_view name);
	// The pages in order: Start-up (launcher only), Display, Body, Weapon, HUD, Controls, Skeleton (development), Advanced.
	std::span<const std::string_view> catalog_pages();
	// Settings no page shows, not even under Advanced > Other: always on, or not offered (owner 2026-12-04).
	bool is_hidden(std::string_view name);
	// A choice value's readable name ("pair" -> "Both eyes per frame"); the value itself when unknown.
	std::string choice_label(std::string_view name, std::string_view value);

	class registry;
	// Whether the tuning pages show (Skeleton, Advanced): the player's show_advanced (off for a new player, saved like any
	// setting); a registry without that setting shows them.
	bool advanced_shown(const registry& store);
	// Whether a choice value is offered now (the Armory's attachment rows offer only what the picked gun has). The game
	// side registers the filter; without one every value is offered.
	using choice_filter = bool (*)(std::string_view setting, std::string_view value, const registry& store);
	void set_choice_filter(choice_filter filter);
	bool choice_offered(std::string_view setting, std::string_view value, const registry& store);
}
