#pragma once

#include "weapon/reload_hands.hpp"

// Physical grenades (docs/tasks/grenades.md): take one from the belt with the off hand, pull the pin
// with the gun hand, throw by letting go while the hand moves. Engine-free; positions in OpenXR
// LOCAL relative to the first-person camera, metres. Tested by tests/reload_test.cpp.
namespace bfvr::weapon
{
	struct grenade_frame
	{
		float seconds{};    // since the last update
		bool hands_valid{};
		v3 off_hand;        // holds and throws the grenade
		v3 gun_hand;        // pulls the pin
		v3 belt;            // grenade pouch
		bool off_grip{};
		bool gun_grip{};
		bool have_grenade{ true }; // the game still has one to throw
		// Empty hands (#38): the gun hand is free (the gun dropped or slung), so it may take the grenade too;
		// then it holds and throws, and the off hand pulls the pin.
		bool either_hand{};
		// #182: the off hand holds the gun by the handguard (free hands): it takes no grenade, and the gun hand's
		// grenade has its pin pulled against that hand (hooked on it, pulled away) or by the teeth.
		bool off_holds_gun{};
		// The mouth (the head's point a little below and ahead of the eyes): a grenade held there a moment
		// takes its pin in the teeth, and yanked away the pin comes out (owner's idea, 2026-11-14).
		bool has_mouth{};
		v3 mouth;
	};

	enum class grenade_event
	{
		none,
		taken,
		pin_pulled,
		thrown,    // with velocity and position
		dropped,   // pin out, let go without a throw: falls at the hand
		put_back,  // pin in: back to the pouch
	};

	struct grenade_result
	{
		grenade_event event{ grenade_event::none };
		v3 velocity;      // thrown / dropped: hand velocity at release
		v3 position;      // where it leaves the hand
		bool holding{};
		bool armed{};
		bool off_busy{};  // keep the off-hand grip from the game
		bool gun_busy{};  // keep the gun-hand grip from the game
		int hand{};       // which hand holds the grenade: 0 = off hand, 1 = gun hand (either_hand)
		bool pin_bitten{}; // the pin is in the teeth (held to the mouth); yank the grenade away to pull it
		bool bite_now{};   // this update the teeth took the pin (a tick)
		bool pin_on_gun{}; // #182: the pin is pulled against the off hand holding the gun (reach_pin_hook)
	};

	struct grenade_config
	{
		float reach_belt{ 0.10f };  // the grenade pouch, high on the chest (body_rig)
		// The other palm this close to the grenade grabs the pin (palms, headset 2026-11-10: 12 cm; owner 2026-12-08, #182:
		// larger with both hands on the grenade).
		float reach_pin{ 0.18f };
		float reach_pin_hook{ 0.10f }; // #182: the grenade this close to the off hand on the gun hooks the pin there
		float pin_pull{ 0.05f };    // the hands pulled this far apart = pin out
		float pin_press_grace{ 0.4f }; // a squeeze this recent still takes the pin on arriving (not one held on the gun)
		float throw_speed{ 1.5f };  // hand speed at release that counts as a throw (m/s)
		float velocity_window{ 0.08f }; // seconds of hand motion averaged into one velocity
		float release_lookback{ 0.15f }; // the throw is the fastest such velocity this long before release
		float mouth_reach{ 0.10f };   // the holding hand's palm this close to the mouth ...
		float bite_seconds{ 0.15f };  // ... this long takes the pin in the teeth
		float mouth_pull{ 0.18f };    // then this far from the mouth pulls it out
	};

	class grenade_hands
	{
	public:
		explicit grenade_hands(const grenade_config& config = {}) : config_(config) {}
		grenade_result update(const grenade_frame& frame);
		void reset();

	private:
		static constexpr int history_size = 32;
		struct sample
		{
			float time{};
			v3 position;
		};

		v3 velocity_ending(int back) const; // averaged over velocity_window, ending back samples ago
		v3 release_velocity() const;

		grenade_config config_;
		bool last_off_grip_{};
		bool last_gun_grip_{};
		bool holding_{};
		int holder_{}; // 0 = the off hand holds the grenade, 1 = the gun hand
		bool armed_{};
		bool pin_held_{};
		bool bitten_{};
		float bite_time_{};
		v3 pin_start_;
		float clock_{};
		float off_pressed_at_{ -1e9f };
		float gun_pressed_at_{ -1e9f };
		sample history_[history_size];
		int history_count_{};
		int history_next_{};
	};
	// #83: a physical throw fires the game's quick throw, which makes the hand grenade (slot 6) the active weapon for
	// ~200 ms, starting ~120 ms after the throw (monitor 2026-11-17). Modules that follow the active weapon keep the
	// previous one through that switch, or the gun hand, the sling and the reload hands flicker.
	constexpr int hand_grenade_slot = 6;
	bool hide_quick_throw_switch(bool throw_pending, int current_slot, int previous_slot);
	// #85: a throw as the game's shot frame needs it. The hand's velocity and its offset from the eyes are in OpenXR LOCAL;
	// the game's grenade starts at its shot frame (x left, y up, z forward along the game's aim). The game's aim is turned
	// along the throw for the moment of it (weapon_swap's action aim, as for the C4, #70), so the speed is all forward and
	// the offset is taken in that frame. Before, LOCAL went in as if it were that frame: every stick or snap turn and the
	// aim's pitch turned the throw away, and the hand's height above the tracking origin went in as height above the eyes.
	struct throw_in_frame
	{
		bool valid{};
		v3 aim;      // unit, LOCAL: where the game's aim must point
		v3 position; // shot frame: x left, y up, z forward (from the eyes)
		v3 speed;    // shot frame
	};
	throw_in_frame throw_along_aim(v3 offset_from_eyes, v3 velocity);
}
