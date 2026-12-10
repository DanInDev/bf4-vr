// Checks the frame memory meter (src/stereo/frame_memory_math.hpp): a frame's peak, each render stage's share,
// frames past the block's size, and the window that starts again once taken.
#include <cstdio>

#include "stereo/frame_memory_math.hpp"

using namespace bfvr::stereo;

namespace
{
	int failures = 0;

	void expect(bool condition, const char* what)
	{
		if (!condition)
		{
			std::printf("FAIL: %s\n", what);
			++failures;
		}
	}

	constexpr std::uint32_t mb = 1024 * 1024;
}

int main()
{
	{
		frame_memory_meter meter;
		meter.end_of_frame(6 * mb, 16 * mb, { 3 * mb, 5 * mb, 6 * mb, 0 });
		const frame_memory_window w = meter.take_window();
		expect(w.frames == 1, "one frame counted");
		expect(w.peak == 6 * mb, "the frame's peak is its use at the frame start");
		expect(w.build_peak == 3 * mb, "the build's share is the use before the render");
		expect(w.eye1_peak == 2 * mb, "the game's eye adds 2 MB");
		expect(w.eye2_peak == 1 * mb, "the second eye adds 1 MB");
		expect(w.scope_peak == 0 && w.scope_frames == 0, "no scope rendered");
		expect(w.over == 0, "nothing over the block");
		expect(meter.take_window().frames == 0, "taking the window starts the next");
	}
	{
		frame_memory_meter meter;
		meter.end_of_frame(9 * mb, 16 * mb, { 3 * mb, 5 * mb, 6 * mb, 9 * mb });
		meter.end_of_frame(17 * mb, 16 * mb, { 3 * mb, 5 * mb, 6 * mb, 17 * mb });
		const frame_memory_window w = meter.take_window();
		expect(w.scope_frames == 2, "both frames rendered the scope");
		expect(w.scope_peak == 11 * mb, "the scope's share is from the second eye's end");
		expect(w.over == 1, "the frame asking for 17 of 16 MB is over");
		expect(w.peak == 17 * mb, "the peak includes refused requests");
		expect(meter.total_over() == 1 && meter.total_frames() == 2, "totals kept");
		expect(meter.lifetime().peak == 17 * mb, "the lifetime keeps the peak after the window is taken");
	}
	{
		frame_memory_meter meter;
		meter.end_of_frame(4 * mb, 16 * mb, { 3 * mb, 2 * mb, 0, 0 });
		const frame_memory_window w = meter.take_window();
		expect(w.eye1_peak == 0, "a mark below the one before (block emptied between) adds nothing");
		expect(w.eye2_peak == 0, "an unreached stage adds nothing");
	}
	{
		frame_memory_meter meter;
		meter.end_of_frame(8 * mb, 16 * mb, { 3 * mb, 5 * mb, 0, 8 * mb });
		expect(meter.take_window().scope_peak == 3 * mb, "without a second eye the scope's share is from the game's eye");
	}
	if (failures == 0)
	{
		std::printf("frame_memory: all checks passed\n");
	}
	return failures == 0 ? 0 : 1;
}
