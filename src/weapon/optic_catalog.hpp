#pragma once

#include <cstddef>

#include "weapon/optics.hpp"

// O1 (docs/tasks/optics-architecture.md, docs/optics.md): one record per optic, not per gun. Every sight the mod knows
// is a row here with what is measured about it and what is still assumed or open, so a gun with a known optic (the
// multiplayer case: many guns, the same optics) needs no optic work of its own. Engine-free;
// tests/optic_catalog_test.cpp. weapon/optics classifies unlock names through it.
namespace bfvr::weapon
{
	// How a field came to be: the census status of docs/optics.md.
	enum class known : int
	{
		open = 0,     // not measured, no stand-in either
		assumed = 1,  // a stand-in: the nominal value of its name or a value typical of its class of real optic
		measured = 2, // measured in the game (the evidence names where)
	};

	// O6 (#166): what the optic's glass shows. A night-vision or thermal sight shows its picture in the eyepiece only; the
	// rest of the view stays as the eye sees it (the game's own aim through one turns the whole screen green).
	enum class optic_vision : int
	{
		day = 0,
		night = 1,   // image intensifier: amplified light on a green phosphor, grain in the dark
		thermal = 2, // white-hot thermal imager
	};

	struct optic_record
	{
		const char* key{};        // the unlock name's optic part, lowercase letters and digits ("pkas" for PK-AS), a prefix
		const char* name{};       // as the game's unlock names spell it
		optic_kind kind{ optic_kind::none };
		float power{ 1.0f };      // nominal; the game's zoom data wins once read (#138)
		known power_known{ known::assumed };
		float sp_power{};         // the campaign's zoom data measured (#138); 0 = not yet
		bool clear_at_hip{};      // see-through without the game's aim (a holo); unknown counts as not
		// The eyepiece, in the optic's frame (stereo/optic_model): its origin is the game's eye point on the sight line, where
		// the game's own aim puts the eye and so where the optic's exit pupil sits.
		float field{ 0.38f };     // apparent half field, as a slope (the field stop; Great Destroyer's 0.38)
		float exit_pupil{};       // radius, metres, of the real optic's class (objective / power); the VR eye box is its floor
		float eye_relief{};       // metres behind the eyepiece where the exit pupil sits (the real optic's); 0 = at the eye point
		float eyepiece{};         // metres ahead of the eye point: the eyepiece glass (0 = open)
		float eyepiece_radius{};  // metres (0 = open)
		known eyepiece_known{ known::open };
		const char* glass{ "" };  // how the eye render shows its glass: the game's lens draws found on the line
		known glass_known{ known::open };
		// The game's zoom model of it (its own flat aim view) is a black card with a hole: the mod draws the hip model, the
		// real scope, instead (weapon/zoom_mesh). The rifle scopes (M40A5, Prologue 2026-12-04).
		bool zoom_card{};
		known zoom_card_known{ known::open };
		const char* evidence{ "" };
		optic_vision vision{ optic_vision::day };
	};

	// Every record, in match order (reflex names before the magnified names they start with: "pkas" before "pka").
	const optic_record* optic_catalog(std::size_t& count);
	// The record of an unlock name ("U_AK12_PK-AS", "U_CS-LR4_Ballistic_Scope"); null for a part that is no optic (a grip, a
	// barrel, a camo). The part after the gun's name decides; for "..._<name>_Scope" the part before "Scope" first.
	const optic_record* find_optic(const char* unlock_name);
	// The record by its key ("magnifier"), exact.
	const optic_record* optic_by_key(const char* key);

	// The eyepiece the picture is placed at, metres ahead of the game's eye point along the sight line, and its radius:
	// this gun's own when measured (weapon: the gun's name, U_SRS), else the optic's, else the 14.8 cm / 2 cm stand-in.
	// known: measured or from the catalog (the exit pupil then sits the optic's eye relief behind it).
	struct eyepiece_place
	{
		float distance{};
		float radius{};
		bool known{};
	};
	eyepiece_place eyepiece_for(const optic_record* record, const char* weapon);
	// #185: the radius, metres, around the sight line within which the optic's reticle quad is its glass (the opening the
	// reticle is seen through); 0 = unknown, the whole quad.
	float reticle_window_for(const optic_record* record);
}
