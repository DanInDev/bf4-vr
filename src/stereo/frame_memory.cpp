#include "stereo/frame_memory.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

#include <MinHook.h>

#include "common/log.hpp"
#include "safety/mp_guard.hpp"
#include "stereo/frame_memory_math.hpp"
#include "core/game_addresses.hpp"

namespace bfvr::stereo::frame_memory
{
	namespace
	{
#if defined(_M_X64)
		// The game's side (build 179547, re/notes/stereo-rendering.md "Frame memory"). The shader system (vtable 0x141DCEB00)
		// holds its settings in use at +0xA8 (ShaderSystemSettings: FrameMemoryBufferSize at +0x10), settings waiting at +0xB0
		// and the block at +0xB8. The block: +0x00 buffer, +0x08 size, +0x0C alignment, +0x10 owned, +0x14 used, +0x18
		// allocator, +0x20 name. Its frame start (slot 9) takes waiting settings (slot 30, 0x140BCF400), then empties the block
		// (0x140E37ED0) as its last call.
		constexpr std::size_t system_settings = 0xa8, system_block = 0xb8, settings_size = 0x10;
		constexpr std::size_t block_size = 0x08, block_used = 0x14;

		struct code
		{
			std::uintptr_t at;
			std::uint8_t bytes[16];
			std::size_t length;
			const char* what;
		};
		constexpr code checked[] = {
			{ 0x140bb4d30, { 0x40, 0x53, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8b, 0x01, 0xff, 0x81, 0xf0, 0x01, 0x00, 0x00 }, 15,
				"the shader system's frame start" },
			{ 0x140bb4ddd, { 0x48, 0x8b, 0x8b, 0xb8, 0x00, 0x00, 0x00 }, 7, "its block at +0xB8" },
			{ 0x140bb4dec, { 0xe8 }, 1, "its call that empties the block" },
			{ 0x140e37ed0, { 0xc7, 0x41, 0x14, 0x00, 0x00, 0x00, 0x00, 0xc3 }, 8, "the emptying (use at +0x14)" },
			{ 0x14064d992, { 0xf0, 0x44, 0x0f, 0xc1, 0x41, 0x14, 0x41, 0x8d, 0x04, 0x10, 0x3b, 0x41, 0x08 }, 13,
				"a request of the block (use at +0x14, size at +0x08)" },
		};
		constexpr std::uintptr_t shader_system_vtable_179547 = 0x141dceb00;
		constexpr std::uintptr_t frame_start_address_179547 = 0x140bb4d30;
		std::uintptr_t frame_start_address() { return ::bfvr::game::at(static_cast<std::uintptr_t>(frame_start_address_179547)); }

		using frame_start_t = void(__fastcall*)(void* system, float a, float b);
		frame_start_t original_frame_start{};

		std::atomic<std::uint8_t*> shader_system{};
		std::atomic<std::uint64_t> starts{};
		std::atomic<std::uint64_t> other_systems{}; // frame starts of a shader system other than the first seen
		std::atomic<std::uint32_t> marks[4]{};
		std::atomic<bool> faulted{};

		std::mutex meter_lock;
		frame_memory_meter meter;
		ULONGLONG last_over_log{};
		std::uint64_t over_since_log{};

		// Plain reads, guarded: a block that is not where it was read to be stops the measuring, not the game.
		bool read_block(const std::uint8_t* system, std::uint32_t* used, std::uint32_t* size, std::uint32_t* configured)
		{
			__try
			{
				const std::uint8_t* const block = *reinterpret_cast<std::uint8_t* const*>(system + system_block);
				if (!block)
				{
					return false;
				}
				*used = *reinterpret_cast<const volatile std::uint32_t*>(block + block_used);
				*size = *reinterpret_cast<const std::uint32_t*>(block + block_size);
				const std::uint8_t* const settings = *reinterpret_cast<std::uint8_t* const*>(system + system_settings);
				*configured = settings ? *reinterpret_cast<const std::uint32_t*>(settings + settings_size) : 0;
				return true;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				return false;
			}
		}

		void note_fault()
		{
			if (!faulted.exchange(true))
			{
				log::write("frame memory: the block could not be read; measuring stopped");
			}
		}

		void __fastcall frame_start_detour(void* system, float a, float b)
		{
			++starts;
			auto* const self = static_cast<std::uint8_t*>(system);
			std::uint8_t* expected = nullptr;
			if (!shader_system.compare_exchange_strong(expected, self) && expected != self)
			{
				++other_systems;
			}
			else if (!faulted.load(std::memory_order_relaxed))
			{
				std::uint32_t used = 0, size = 0, configured = 0;
				if (read_block(self, &used, &size, &configured))
				{
					frame_memory_marks frame{};
					frame.eye1_start = marks[0].exchange(0);
					frame.eye1_end = marks[1].exchange(0);
					frame.eye2_end = marks[2].exchange(0);
					frame.scope_end = marks[3].exchange(0);
					const std::lock_guard guard(meter_lock);
					meter.end_of_frame(used, size, frame);
					if (used > size)
					{
						++over_since_log;
						const ULONGLONG now = GetTickCount64();
						if (now - last_over_log >= 10000)
						{
							log::write("frame memory: %llu frame(s) asked for more than the block's %.1f MB (this one %.1f MB: requests past the end got null)",
								static_cast<unsigned long long>(over_since_log), size / 1048576.0, used / 1048576.0);
							last_over_log = now;
							over_since_log = 0;
						}
					}
				}
				else
				{
					note_fault();
				}
			}
			original_frame_start(system, a, b);
		}

		DWORD WINAPI wait_and_hook(LPVOID)
		{
			for (int attempt = 0; attempt < 600; ++attempt)
			{
				if (safety::mod_disabled())
				{
					return 0;
				}
				bool all = true;
				for (const code& c : checked)
				{
					std::uint8_t bytes[16]{};
					const std::uintptr_t at = game::at(c.at);
					if (!at || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(at), bytes, c.length, nullptr)
						|| std::memcmp(bytes, c.bytes, c.length) != 0)
					{
						all = false;
						if (attempt == 599)
						{
							log::write("frame memory: %s at %llx does not match build 179547; not hooked", c.what, static_cast<unsigned long long>(c.at));
						}
						break;
					}
				}
				// The frame start in the shader system's vtable, slot 9.
				std::uintptr_t slot = 0;
				const std::uintptr_t vtable = game::at(shader_system_vtable_179547);
				if (all && (!vtable || !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(vtable + 9 * sizeof(void*)), &slot, sizeof(slot), nullptr)
					|| slot != frame_start_address()))
				{
					all = false;
					if (attempt == 599)
					{
						log::write("frame memory: the shader system's vtable slot 9 is %llx, not the frame start; not hooked", static_cast<unsigned long long>(slot));
					}
				}
				if (all)
				{
					auto* const target = reinterpret_cast<void*>(frame_start_address());
					MH_STATUS status = MH_Initialize();
					if (status == MH_OK || status == MH_ERROR_ALREADY_INITIALIZED)
					{
						status = MH_CreateHook(target, reinterpret_cast<void*>(&frame_start_detour), reinterpret_cast<void**>(&original_frame_start));
						if (status == MH_OK)
						{
							status = MH_EnableHook(target);
						}
					}
					log::write("frame memory: hook on the shader system's frame start %p: %s", target, MH_StatusToString(status));
					return 0;
				}
				Sleep(200);
			}
			return 0;
		}
#endif

		double megabytes(std::uint32_t bytes) { return bytes / 1048576.0; }

		void append_window(std::string& text, const char* name, const frame_memory_window& w)
		{
			char line[512];
			std::snprintf(line, sizeof(line),
				"\n%s: frames=%u peak=%.2f MB (%.0f%% of %.1f) over=%u | build=%.2f eye1=+%.2f eye2=+%.2f scope=+%.2f (scope frames %u)", name, w.frames,
				megabytes(w.peak), w.size ? 100.0 * w.peak / w.size : 0.0, megabytes(w.size), w.over, megabytes(w.build_peak), megabytes(w.eye1_peak),
				megabytes(w.eye2_peak), megabytes(w.scope_peak), w.scope_frames);
			text += line;
		}
	}

	void install()
	{
#if defined(_M_X64)
		if (const HANDLE thread = CreateThread(nullptr, 0, &wait_and_hook, nullptr, 0, nullptr))
		{
			CloseHandle(thread);
		}
#endif
	}

	void mark(stage at)
	{
#if defined(_M_X64)
		const std::uint8_t* const system = shader_system.load(std::memory_order_relaxed);
		if (!system || faulted.load(std::memory_order_relaxed))
		{
			return;
		}
		std::uint32_t used = 0, size = 0, configured = 0;
		if (!read_block(system, &used, &size, &configured))
		{
			note_fault();
			return;
		}
		// 0 means "not reached": a block read empty is kept as 1 byte.
		marks[static_cast<int>(at)].store(used ? used : 1, std::memory_order_relaxed);
#else
		(void)at;
#endif
	}

	std::string report(bool reset)
	{
#if defined(_M_X64)
		const std::uint8_t* const system = shader_system.load();
		std::uint32_t used = 0, size = 0, configured = 0;
		const bool readable = system && read_block(system, &used, &size, &configured);
		char line[512];
		std::snprintf(line, sizeof(line), "framemem: hooked=%d system=%p starts=%llu other_systems=%llu faulted=%d now used=%.2f of %.2f MB (settings %.2f MB)",
			original_frame_start != nullptr ? 1 : 0, static_cast<const void*>(system), static_cast<unsigned long long>(starts.load()),
			static_cast<unsigned long long>(other_systems.load()), faulted.load() ? 1 : 0, readable ? megabytes(used) : 0.0, readable ? megabytes(size) : 0.0,
			readable ? megabytes(configured) : 0.0);
		std::string text = line;
		const std::lock_guard guard(meter_lock);
		const frame_memory_marks& last = meter.last_marks();
		std::snprintf(line, sizeof(line), "\nlast frame: used=%.2f MB marks eye1_start=%.2f eye1_end=%.2f eye2_end=%.2f scope_end=%.2f", megabytes(meter.last_used()),
			megabytes(last.eye1_start), megabytes(last.eye1_end), megabytes(last.eye2_end), megabytes(last.scope_end));
		text += line;
		append_window(text, "since last framemem", meter.take_window());
		append_window(text, "since start/reset", meter.lifetime());
		std::snprintf(line, sizeof(line), "\ntotal frames=%llu over=%llu", static_cast<unsigned long long>(meter.total_frames()),
			static_cast<unsigned long long>(meter.total_over()));
		text += line;
		if (reset)
		{
			meter.reset_lifetime();
			text += "\n(lifetime reset)";
		}
		return text;
#else
		(void)reset;
		return "framemem: BF4 x64 only";
#endif
	}
}
