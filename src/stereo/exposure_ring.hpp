#pragma once

namespace bfvr::stereo
{
	// BF4's eye exposure (flicker brief step 4, re/notes/stereo-rendering.md "Exposure"): every render's post pass copies the
	// scene's 1x1 average luminance into a ring of 4 read-back slots (index at post+0x48, advanced after the copy) and, before
	// that, reads the slot it is about to overwrite, the one written 4 renders earlier. Only the first render of a game frame
	// adapts the exposure (the elapsed time is used up there), so only the first eye's reads matter. With the two eyes alone,
	// 2 renders a frame, the first eye always reads its own slot from 2 frames ago. Each scope render is a third copy that
	// shifts the ring by one; with a scope render every frame (any headset frame rate) the first eye reads the scope render's
	// luminance every frame, which is mostly the black outside the lens scissor (3 stops darker), and the whole view brightens
	// while a scope is up (as far as the exposure clamp allows). Scope renders on separate frames only shift the cadence.
	//
	// The scope render therefore copies into the slot after the one it would use, which only the second eye reads (and never
	// adapts from), and the index is put back afterwards, so the eyes' cadence is never shifted.
	constexpr int exposure_ring_slots = 4;

	constexpr int scope_luminance_slot(int index)
	{
		return (index + 1) % exposure_ring_slots;
	}
}
