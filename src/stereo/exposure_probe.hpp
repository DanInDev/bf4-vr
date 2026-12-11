#pragma once

#include <d3d11.h>

#include <string>

namespace bfvr::stereo::exposure_probe
{
	// Research (flicker brief step 4): every draw into a tiny render target (the exposure chain's last levels, at most
	// 8x8) during one frame's renders, its value read back after the draw, with the small textures the draw read. Shows
	// whether the first eye, the second eye and the scope render share the game's exposure state and what each one sets.
	// Render thread: the eye pass names the render (0 first eye, 1 second eye, 2 scope) at each draw.
	bool armed();
	void frame_begin();
	void after_draw(ID3D11DeviceContext* context, int render);
	void frame_end(ID3D11DeviceContext* context);
	// The game's per-view post state ([renderer + 0x88 + 8 * view index (slot+0x5C8)], build 48785 0x140BBB5F0 `[r8]`): its
	// luminance ring index (+0x48), adapted exposure (+0x1060, +0x1064) and the time since it last adapted (+0x1070),
	// read before and after one render.
	void note_post_state(const void* renderer, const void* slot, int render, bool after);
	// Pipe thread: arms the next frame and waits for its table.
	std::string run();
}
