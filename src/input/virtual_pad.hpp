#pragma once

#include <windows.h>
#include <unknwn.h>

#include <cstdint>

namespace bfvr::input
{
	// BF4 enumerates DirectInput game controllers once at start-up and only creates an XInput pad
	// object for devices its IsXInputDevice check accepts; without a physical pad it never polls
	// XInput. The DirectInput8Create proxy calls this with the result: it replaces *output (an
	// IDirectInput8A) with a wrapper whose EnumDevices also offers a fake "bf-vr virtual pad" to the
	// game's own enumeration callback, and IsXInputDevice is hooked to accept it (re/notes/gamepad.md).
	// The caller is only logged: an overlay may sit between the game and this proxy (#167).
	// Does nothing unless virtual_pad, gamepad and theater are enabled.
	void wrap_direct_input(REFIID interface_id, LPUNKNOWN outer, const void* caller, void** output);

	struct virtual_pad_stats
	{
		std::uint64_t offered{};       // fake devices passed to the game's EnumDevices callback
		std::uint64_t xinput_answers{}; // IsXInputDevice calls answered TRUE for the fake device
	};
	virtual_pad_stats virtual_pad_counts();
}
