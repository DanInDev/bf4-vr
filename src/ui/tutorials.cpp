#include "ui/tutorials.hpp"

namespace bfvr::ui::tutorials
{
	namespace
	{
		// Right-handed defaults (README "Controls"); a left-handed player has the hands swapped, as the texts say "gun hand"
		// and "off hand".
		constexpr entry entries[]{
			{ "panel", "The bf-vr panel",
				"",
				"Hold the left menu button (or both stick clicks for half a second) to open this panel; tap it for the game's pause "
				"menu. Point with either hand and pull the trigger to click. Save keeps your changes in bfvr.ini.",
				trigger::none },
			{ "grab_zones", "Grab zones on your body",
				"",
				"Put a hand into a zone and squeeze its grip. Gun hand: the primary at the sling (belly), the secondary at your gun-side "
				"hip, gadgets over either shoulder. Off hand: magazines on the low chest down to the hip, grenades high on the chest, "
				"the knife high on the off-hand side. Let go of a gun and it flies back to the sling or its holster.",
				trigger::none },
			{ "two_hands", "Two hands on the gun",
				"",
				"Put the off hand on the handguard (or the foregrip) and squeeze its grip: the gun points along both hands. On a pistol, "
				"close the off hand round the gun hand. Gripping the magazine in the gun holds it too. The off-hand trigger switches the "
				"light, laser or magnifier.",
				trigger::none },
			{ "reload", "Reloading by hand",
				"",
				"B drops the magazine (guns with a release button); on others pull it out with the off hand. Take a new one from the "
				"low chest, push it into the magazine well, then pull the charging handle or press B for the bolt catch if the chamber "
				"is empty. Bolt actions: up, back, forward, down. Pump guns: shell by shell, then work the pump.",
				trigger::none },
			{ "aim", "Aiming",
				"",
				"Bring the gun's sight up to your eye: the game aims down it and scopes magnify. Shots leave the barrel, wherever "
				"your head looks.",
				trigger::none },
			{ "squad", "Squad attack",
				"",
				"Raise the off hand to eye level or above, a little ahead of your head, and squeeze its grip: your squad attacks what "
				"you are looking at. Off: Weapon > Hands and melee, Squad order by hand.",
				trigger::none },
			{ "ladders", "Ladders",
				"",
				"Let go of the gun, reach for a rung and squeeze: pull it down to climb up, push it up to climb down, hand over hand. "
				"At the top keep pulling to climb over; from the top, kneel at the edge and grip the ladder's hooks.",
				trigger::none },
			{ "driving", "Driving",
				"Driving: the left stick steers and drives.\nOut: a hand out to the side, hold its grip, or hold left X.",
				"The left stick drives: sideways steers, forward is throttle, back brakes and reverses. With Drive with set to Steering "
				"wheel (Controls > Driving), squeeze both grips to hold the wheel and turn it; right trigger throttle, left trigger brake. "
				"To get out, reach a hand out to your side, as if for the door, and hold its grip for half a second, or hold the left X "
				"(in a vehicle it does not open the game menu: the left menu button does).",
				trigger::vehicle },
		};

		bool line_is(std::string_view line, std::string_view id)
		{
			while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
			{
				line.remove_suffix(1);
			}
			return line == id;
		}
	}

	std::span<const entry> all()
	{
		return entries;
	}

	const entry* find(std::string_view id)
	{
		for (const entry& item : entries)
		{
			if (item.id == id)
			{
				return &item;
			}
		}
		return nullptr;
	}

	bool seen(std::string_view file, std::string_view id)
	{
		while (!file.empty())
		{
			const std::size_t end = file.find('\n');
			if (line_is(file.substr(0, end), id))
			{
				return true;
			}
			if (end == std::string_view::npos)
			{
				break;
			}
			file.remove_prefix(end + 1);
		}
		return false;
	}

	std::string with_seen(std::string_view file, std::string_view id)
	{
		std::string result(file);
		if (seen(file, id))
		{
			return result;
		}
		if (!result.empty() && result.back() != '\n')
		{
			result += '\n';
		}
		result += id;
		result += '\n';
		return result;
	}

	const entry* due(trigger when, std::string_view file, bool pop_ups_on)
	{
		if (!pop_ups_on || when == trigger::none)
		{
			return nullptr;
		}
		for (const entry& item : entries)
		{
			if (item.when == when && !item.pop_up.empty() && !seen(file, item.id))
			{
				return &item;
			}
		}
		return nullptr;
	}
}
