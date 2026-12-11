// Simulates BF4's luminance read-back ring (src/stereo/exposure_ring.hpp) over frames with the two eyes and a scope render
// on some frames: without the guard the first eye (the only render that adapts the exposure) reads the scope's luminance;
// with it, it reads only its own.
#include <cstdio>
#include <initializer_list>

#include "stereo/exposure_ring.hpp"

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

	enum source { none, eye1, eye2, scope };

	struct ring
	{
		source slot[exposure_ring_slots]{ none, none, none, none };
		int index = 0;

		// One render's post pass: reads the slot it is about to overwrite, then copies into it and advances.
		source render(source who)
		{
			const source read = slot[index];
			slot[index] = who;
			index = (index + 1) % exposure_ring_slots;
			return read;
		}

		source render_scope(bool guarded)
		{
			if (!guarded)
			{
				return render(scope);
			}
			const int kept = index;
			index = scope_luminance_slot(kept);
			const source read = render(scope);
			index = kept;
			return read;
		}
	};

	// Counts the first eye's reads of each source over `frames`, a scope render every `scope_every` frames (0 = never).
	void run(bool guarded, int frames, int scope_every, int counts[4])
	{
		ring r;
		for (int f = 0; f < frames; ++f)
		{
			++counts[r.render(eye1)];
			r.render(eye2);
			if (scope_every > 0 && f % scope_every == 0)
			{
				r.render_scope(guarded);
			}
		}
	}
}

int main()
{
	expect(scope_luminance_slot(0) == 1 && scope_luminance_slot(3) == 0, "the slot after the index, wrapped");
	for (int every : { 1, 2, 3, 5 })
	{
		int unguarded[4]{}, guarded[4]{};
		run(false, 600, every, unguarded);
		run(true, 600, every, guarded);
		char what[96];
		// Only a scope render on consecutive frames reaches the first eye's read (4 renders later); otherwise the second
		// eye overwrites its slot first. At headset frame rates the scope renders every frame.
		std::snprintf(what, sizeof(what), "scope every %d frame(s): without the guard the first eye reads the scope", every);
		expect(every == 1 ? unguarded[scope] >= 590 : unguarded[scope] == 0, what);
		std::snprintf(what, sizeof(what), "scope every %d frame(s): with the guard the first eye reads only its own", every);
		expect(guarded[scope] == 0 && guarded[eye2] == 0 && guarded[eye1] >= 590, what);
	}
	{
		int counts[4]{};
		run(false, 600, 0, counts);
		expect(counts[scope] == 0 && counts[eye2] == 0, "no scope: the first eye reads its own");
	}
	if (failures == 0)
	{
		std::printf("exposure_ring: all passed\n");
	}
	return failures == 0 ? 0 : 1;
}
