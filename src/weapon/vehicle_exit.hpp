#pragma once

#include "weapon/reload_hands.hpp"

// Getting out of a vehicle by hand (#180): in a vehicle either hand reaches out to its own side (the door, the boat's
// gunwale), below the eyes, and holds its grip for a moment; then the game's interact (keyboard E, BF4's "enter/exit
// vehicle") is held until the grip opens. The hold keeps a hand that swings out while steering, or brushes the door, from
// leaving the car. On foot the use reach (weapon/use_reach) needs the soldier's arms, which a vehicle seat does not draw,
// so this reads the controllers. Engine-free; OpenXR LOCAL metres. Tested by tests/vehicle_exit_test.cpp.
namespace bfvr::weapon
{
	struct vehicle_exit_frame
	{
		float seconds{};
		bool head_valid{};
		v3 head;          // between the eyes
		float head_yaw{}; // atan2(-forward.x, -forward.z), as use_frame
		bool hand_valid[2]{};
		v3 hand[2];       // 0 left, 1 right: the controllers' grip points
		bool grip[2]{};
		bool button{};    // the left Y (switch weapon on foot): held, it gets out too (owner 2026-12-14; X stays the menu)
		bool busy{};      // the panel is open
	};

	struct vehicle_exit_result
	{
		bool exit{};      // the interact key is down
		int hand{ -1 };   // the hand reaching out (or holding the exit)
		float progress{}; // 0..1 of the hold before the exit
	};

	struct vehicle_exit_config
	{
		// A seat's hands rest within ~25 cm of the head's line (a wheel's rim, handlebars, a gun's grips); the door or the
		// boat's side is at arm's length out.
		float min_out{ 0.38f };      // to the hand's own side of the head
		float max_up{ 0.15f };       // not raised (a wave, the squad signal)
		float min_down{ -0.85f };
		float min_forward{ -0.35f }; // from a little behind the head ...
		float max_forward{ 0.60f };  // ... to well ahead
		float hold_seconds{ 0.5f };
		float button_seconds{ 0.3f }; // a press, not a brush of the thumb
	};

	class vehicle_exit
	{
	public:
		explicit vehicle_exit(const vehicle_exit_config& config = {}) : config_(config) {}
		vehicle_exit_result update(const vehicle_exit_frame& frame);
		void reset();

	private:
		bool reaching_out(const vehicle_exit_frame& frame, int hand) const;

		vehicle_exit_config config_;
		int hand_{ -1 };
		float held_{};
		bool exiting_{};
		bool by_button_{};
	};
}
