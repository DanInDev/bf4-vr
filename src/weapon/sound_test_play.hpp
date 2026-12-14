#pragma once

// The Sound page's test row (weapon/sound_test): plays its choice once, a mod cue (the gun in hand's WAV when there is
// one) or the gun in hand's own reload sound. False when nothing plays (off, or no game sound for this gun or event).
namespace bfvr::weapon
{
	bool play_sound_test(const char* choice);
}
