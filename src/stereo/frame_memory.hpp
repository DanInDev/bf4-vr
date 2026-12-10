#pragma once

#include <cstdint>
#include <string>

// The game's memory for one frame (src/stereo/frame_memory_math.hpp), measured: the shader system's frame start
// (vtable slot 9, 0x140BB4D30) is hooked and reads the block's use just before the game empties it, and the eye pass marks
// the use at each stage of its render. Nothing is changed. BF4 x64 only. Layout and evidence: re/notes/stereo-rendering.md
// "Frame memory".
namespace bfvr::stereo::frame_memory
{
	// Waits on a thread of its own for the decrypted code, checks it and hooks.
	void install();

	enum class stage
	{
		eye1_start,
		eye1_end,
		eye2_end,
		scope_end,
	};
	// The eye pass, on the render thread: the block's use now, kept for this frame.
	void mark(stage at);

	// Pipe "framemem [reset]": the block's size and use, the window since the last call and the whole run.
	std::string report(bool reset);
}
