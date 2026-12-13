#include "weapon/attachment_kit.hpp"

#include <cctype>
#include <cstring>
#include <string_view>

namespace bfvr::weapon
{
	namespace
	{
		std::string flat(const char* text)
		{
			std::string out;
			for (const char* c = text; *c; ++c)
			{
				if (std::isalnum(static_cast<unsigned char>(*c)))
				{
					out += static_cast<char>(std::tolower(static_cast<unsigned char>(*c)));
				}
			}
			return out;
		}

		bool ends_with(std::string_view text, std::string_view ending)
		{
			return text.size() >= ending.size() && text.substr(text.size() - ending.size()) == ending;
		}

		struct rail_name_entry
		{
			const char* ending; // the flat name's ending
			rail_kind kind;
		};
		constexpr rail_name_entry rails[] = {
			{ "flashlight", rail_kind::light },
			{ "tacticallight", rail_kind::light },
			{ "greenlaser", rail_kind::laser },
			{ "targetpointer", rail_kind::laser },
			{ "tribeam", rail_kind::laser },
			{ "peq15", rail_kind::light_laser },
			{ "pistolcombo", rail_kind::light_laser },
			{ "storm", rail_kind::rangefinder },
		};
		constexpr const char* muzzles[] = { "silencer", "pbs4", "compensator", "muzzlebrake", "flashsuppressor", "flashhider" };
	}

	attachment_info classify_attachment(const char* unlock_name)
	{
		attachment_info info;
		if (!unlock_name || !*unlock_name)
		{
			return info;
		}
		const std::string name = flat(unlock_name);
		// The part after the gun's name, as it is spelled: "_40mm_" and "_12g_" are the underslung launchers' marks
		// (U_M416_40mm_HE, U_M416_12g_Slug); no gun's name holds them.
		const std::string raw = unlock_name;
		if (raw.find("_40mm_") != std::string::npos || raw.find("_12g_") != std::string::npos)
		{
			info.slot = attachment_slot::underbarrel;
			info.underbarrel = underbarrel_kind::launcher;
			return info;
		}
		if (ends_with(name, "bipod"))
		{
			info.slot = attachment_slot::underbarrel;
			info.underbarrel = underbarrel_kind::bipod;
			return info;
		}
		if (const foregrip_kind grip = classify_foregrip(unlock_name); grip != foregrip_kind::none)
		{
			info.slot = attachment_slot::underbarrel;
			info.underbarrel = underbarrel_kind::grip;
			info.grip = grip;
			return info;
		}
		for (const rail_name_entry& entry : rails)
		{
			if (ends_with(name, entry.ending))
			{
				info.slot = attachment_slot::rail;
				info.rail = entry.kind;
				return info;
			}
		}
		if (ends_with(name, "cantedironsights"))
		{
			info.slot = attachment_slot::secondary;
			info.canted = true;
			return info;
		}
		for (const char* ending : muzzles)
		{
			if (ends_with(name, ending))
			{
				info.slot = attachment_slot::muzzle;
				return info;
			}
		}
		if (ends_with(name, "heavybarrel"))
		{
			info.slot = attachment_slot::barrel;
			return info;
		}
		if (const optic_record* optic = find_optic(unlock_name))
		{
			info.slot = optic->kind == optic_kind::magnifier ? attachment_slot::secondary : attachment_slot::optic;
			info.optic = optic;
		}
		return info;
	}

	const char* slot_name(attachment_slot slot)
	{
		switch (slot)
		{
		case attachment_slot::optic: return "optic";
		case attachment_slot::secondary: return "secondary";
		case attachment_slot::underbarrel: return "underbarrel";
		case attachment_slot::rail: return "rail";
		case attachment_slot::muzzle: return "muzzle";
		case attachment_slot::barrel: return "barrel";
		default: return "unknown";
		}
	}

	const char* rail_name(rail_kind kind)
	{
		switch (kind)
		{
		case rail_kind::light: return "light";
		case rail_kind::laser: return "laser";
		case rail_kind::light_laser: return "light+laser";
		case rail_kind::rangefinder: return "rangefinder";
		default: return "none";
		}
	}

	attachment_kit read_kit(const std::vector<std::string>& unlock_names, const char* weapon_name)
	{
		attachment_kit kit;
		for (const std::string& name : unlock_names)
		{
			if (weapon_name && name == weapon_name)
			{
				continue;
			}
			const attachment_info info = classify_attachment(name.c_str());
			switch (info.slot)
			{
			case attachment_slot::optic:
				if (!kit.optic)
				{
					kit.optic = info.optic;
				}
				break;
			case attachment_slot::secondary:
				if (info.optic)
				{
					kit.magnifier = info.optic;
				}
				kit.canted = kit.canted || info.canted;
				break;
			case attachment_slot::underbarrel:
				if (info.underbarrel == underbarrel_kind::grip && kit.grip == foregrip_kind::none)
				{
					kit.grip = info.grip;
				}
				kit.bipod = kit.bipod || info.underbarrel == underbarrel_kind::bipod;
				kit.launcher = kit.launcher || info.underbarrel == underbarrel_kind::launcher;
				break;
			case attachment_slot::rail:
				if (kit.rail == rail_kind::none)
				{
					kit.rail = info.rail;
				}
				break;
			case attachment_slot::muzzle:
				kit.muzzle = true;
				break;
			case attachment_slot::barrel:
				kit.heavy_barrel = true;
				break;
			default:
				kit.unknown.push_back(name);
				break;
			}
		}
		return kit;
	}
}
