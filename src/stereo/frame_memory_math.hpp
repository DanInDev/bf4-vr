#pragma once

#include <cstdint>

// The game's memory for one frame ("shaderFrame", ShaderSystemSettings.FrameMemoryBufferSize): one block out of which a
// frame's draw lists, matrices and bones are handed out piece by piece; its use only grows within a frame (a refused
// request adds to it too, and gets null back, which nothing in the game checks) and the shader system's frame start empties
// it. Great Destroyer (BF3, src/framemem.h) found it overflowing with two eyes and a scope: later draws got garbage bones
// and matrices. This meter takes what each frame used, split by the mod's stages of the render, with nothing of the game's.
namespace bfvr::stereo
{
	// The block's use read at points of one frame's render (0: not reached this frame).
	struct frame_memory_marks
	{
		std::uint32_t eye1_start{}; // before the game's own eye render
		std::uint32_t eye1_end{};   // after it
		std::uint32_t eye2_end{};   // after the mod's second eye
		std::uint32_t scope_end{};  // after the scope's world render
	};

	struct frame_memory_window
	{
		std::uint32_t frames{};
		std::uint32_t size{};       // the block's size, bytes
		std::uint32_t peak{};       // the most a frame used
		std::uint32_t over{};       // frames that asked for more than the block holds
		std::uint32_t build_peak{}; // the most used before the render began (the client side's draw lists)
		std::uint32_t eye1_peak{};  // the most the game's eye render added
		std::uint32_t eye2_peak{};  // the most the second eye added
		std::uint32_t scope_peak{}; // the most the scope render added
		std::uint32_t scope_frames{};
	};

	class frame_memory_meter
	{
	public:
		// At the frame start, before the game empties the block: "used" is the whole frame's.
		void end_of_frame(std::uint32_t used, std::uint32_t size, const frame_memory_marks& marks)
		{
			last_used_ = used;
			last_size_ = size;
			last_marks_ = marks;
			++total_frames_;
			add(window_, used, size, marks);
			add(lifetime_, used, size, marks);
			if (used > size)
			{
				++total_over_;
			}
		}

		// The window since the last take; taking it starts the next.
		frame_memory_window take_window()
		{
			const frame_memory_window taken = window_;
			window_ = {};
			return taken;
		}
		const frame_memory_window& lifetime() const { return lifetime_; }
		void reset_lifetime() { lifetime_ = {}; }
		std::uint32_t last_used() const { return last_used_; }
		std::uint32_t last_size() const { return last_size_; }
		const frame_memory_marks& last_marks() const { return last_marks_; }
		std::uint64_t total_frames() const { return total_frames_; }
		std::uint64_t total_over() const { return total_over_; }

		// What a stage added: its end less the mark before it; 0 when either was not reached or the block was emptied between.
		static std::uint32_t share(std::uint32_t before, std::uint32_t after) { return before && after >= before ? after - before : 0; }

	private:
		static void raise(std::uint32_t& value, std::uint32_t candidate)
		{
			if (candidate > value)
			{
				value = candidate;
			}
		}

		static void add(frame_memory_window& w, std::uint32_t used, std::uint32_t size, const frame_memory_marks& m)
		{
			++w.frames;
			w.size = size;
			raise(w.peak, used);
			if (used > size)
			{
				++w.over;
			}
			raise(w.build_peak, m.eye1_start);
			raise(w.eye1_peak, share(m.eye1_start, m.eye1_end));
			raise(w.eye2_peak, share(m.eye1_end, m.eye2_end));
			if (m.scope_end)
			{
				++w.scope_frames;
				raise(w.scope_peak, share(m.eye2_end ? m.eye2_end : m.eye1_end, m.scope_end));
			}
		}

		frame_memory_window window_{}, lifetime_{};
		frame_memory_marks last_marks_{};
		std::uint32_t last_used_{}, last_size_{};
		std::uint64_t total_frames_{}, total_over_{};
	};
}
