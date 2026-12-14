#include "stereo/eye_pass.hpp"

#include <windows.h>
#include <smmintrin.h>
#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include <d3dcompiler.h>
#include <MinHook.h>

#include "common/log.hpp"
#include "safety/mp_guard.hpp"
#include "body/arm_pose.hpp"
#include "stereo/aim_depth.hpp"
#include "stereo/constant_patch.hpp"
#include "stereo/eyepiece_finder.hpp"
#include "stereo/eyepiece_math.hpp"
#include "stereo/eye_math.hpp"
#include "stereo/extra_mesh.hpp"
#include "stereo/exposure_probe.hpp"
#include "stereo/exposure_ring.hpp"
#include "stereo/frame_memory.hpp"
#include "stereo/muzzle_quads.hpp"
#include "stereo/scope.hpp"
#include "stereo/scope_compose.hpp"
#include "stereo/scope_math.hpp"
#include "stereo/scope_scissor.hpp"
#include "stereo/foveation.hpp"
#include "stereo/lens_math.hpp"
#include "stereo/optic_model.hpp"
#include "weapon/zoom_mesh.hpp"
#include "core/game_addresses.hpp"

using Microsoft::WRL::ComPtr;

namespace bfvr::stereo
{
	namespace
	{
		// void per_view_render(WorldRenderer*, ViewSlot*, SlotContext*), only caller the world
		// renderer frame 0x140CE56F0, once per slot (count +0x214, slot 0 at +0x280).
		constexpr std::uint64_t per_view_render_address_179547 = 0x140ce7ea0;
		std::uintptr_t per_view_render_address() { return ::bfvr::game::at(static_cast<std::uintptr_t>(per_view_render_address_179547)); }
		// push rbp; push rsi; push rdi; push r12; push r13; push r14; push r15; lea rbp,[rsp-1A70h]; mov eax,1B80h
		constexpr std::uint8_t per_view_render_prologue[] = { 0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
			0x48, 0x8d, 0xac, 0x24, 0x90, 0xe5, 0xff, 0xff, 0xb8, 0x80, 0x1b, 0x00 };
		using per_view_render_t = void(__fastcall*)(void* renderer, std::uint8_t* slot, void* context);
		per_view_render_t original_per_view_render{};

		// RenderView::update(view, flags): rebuilds the matrices whose dirty bits (+0xE0) are set.
		constexpr std::uint64_t view_update_address_179547 = 0x140b8c180;
		std::uintptr_t view_update_address() { return ::bfvr::game::at(static_cast<std::uintptr_t>(view_update_address_179547)); }
		// mov [rsp+8],rbx; push rdi; sub rsp,20h; mov eax,edx; mov edi,edx; mov rbx,rcx
		constexpr std::uint8_t view_update_prologue[] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x8b, 0xc2,
			0x8b, 0xfa, 0x48, 0x8b, 0xd9 };
		using view_update_t = void(__fastcall*)(void* view, unsigned flags);
		view_update_t view_update{};

		// View slot layout (filled by 0x140CF1D00 each frame): RenderViews at +0x630 and +0xB10,
		// sub-pass copies at +0x186A0 and +0x19060 (stride 0x4E0, count +0x33FB8).
		constexpr std::size_t slot_size = 0x34000;
		constexpr std::size_t slot_views[] = { 0x630, 0xb10 };
		constexpr std::size_t sub_views[] = { 0x186a0, 0x19060 };
		constexpr std::size_t sub_view_stride = 0x4e0;
		constexpr std::size_t sub_view_count = 0x33fb8;
		constexpr std::size_t transform = 0x40;
		constexpr std::size_t dirty_flags = 0xe0;
		constexpr std::size_t view_fov_y = 0xb4;  // radians
		constexpr std::size_t view_aspect = 0xc4;
		constexpr std::size_t view_fov_x = 0x250; // radians, kept in step by setFovY / setAspect

		std::atomic<int> mode{};
		std::atomic<float> shift{ 0.064f };
		std::atomic<std::uint64_t> frames{};
		std::atomic<std::uint64_t> pairs{};
		std::atomic<std::uint64_t> rejected{};
		std::atomic<std::uint64_t> abandoned{};
		std::atomic<float> extra_ms{};
		eye_math::eye_pair pair; // render thread only
		std::unique_ptr<std::uint8_t[]> snapshot;

		std::atomic<ID3D11Resource*> back_buffer{};
		std::mutex image_lock;
		ComPtr<ID3D11Texture2D> image;
		ComPtr<ID3D11Texture2D> image_second; // the second eye at the same point of the frame

		// Constant-buffer bindings with offsets (ID3D11DeviceContext1, d3d11_1.h order): every draw
		// binds 256-byte blocks of two 1 MB dynamic arenas that job threads filled earlier.
		// Plain bindings and draws, recorded by eyeprobe only (d3d11.h order).
		constexpr int vs_set_constant_buffers_slot = 7;
		constexpr int ps_set_constant_buffers_slot = 16;
		constexpr int draw_indexed_slot = 12;
		constexpr int draw_indexed_instanced_slot = 20;
		using set_constant_buffers_t = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11Buffer* const*);
		using draw_indexed_t = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT);
		using draw_indexed_instanced_t = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);
		set_constant_buffers_t original_vs_set_constant_buffers{};
		set_constant_buffers_t original_ps_set_constant_buffers{};
		draw_indexed_t original_draw_indexed{};
		draw_indexed_instanced_t original_draw_indexed_instanced{};
		constexpr int draw_slot = 13;
		constexpr int draw_instanced_slot = 21;
		using draw_t = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT);
		using draw_instanced_t = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT);
		draw_t original_draw{};
		draw_instanced_t original_draw_instanced{};
		constexpr int vs_set_constant_buffers1_slot = 119;
		constexpr int ps_set_constant_buffers1_slot = 123;
		constexpr int cs_set_constant_buffers1_slot = 124;
		constexpr int map_slot = 14;
		using map_t = HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE*);
		map_t original_map{};
		using set_constant_buffers1_t = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11Buffer* const*, const UINT*, const UINT*);
		set_constant_buffers1_t original_vs_set_constant_buffers1{};
		set_constant_buffers1_t original_ps_set_constant_buffers1{};
		set_constant_buffers1_t original_cs_set_constant_buffers1{};

		// Eye-2 constants (flag 8). The arenas are dynamic constant buffers written through a
		// persistent NO_OVERWRITE mapping; their CPU address is taken from Map. While the second eye
		// renders, every binding of an arena block that holds the centre camera is redirected to a
		// copy in our own buffer with the eye's matrices (constant_patch).
		// Arenas are recreated on level loads: each tracked one is referenced (never freed under us) and the
		// one mapped longest ago is dropped when the table is full; only recently mapped ones are read back.
		struct arena
		{
			ComPtr<ID3D11Resource> buffer;
			const std::uint8_t* cpu{};
			UINT size{};
			ULONGLONG last_map{};
			unsigned eye_discards{}; // maps with DISCARD since the current eye render began (#39 stray draws)
		};
		constexpr ULONGLONG arena_idle_ms = 1000;
		std::mutex arena_lock;
		// Headset 2026-12-04: with a magnified optic up BF4 mapped 11 arenas; a table of 8
		// dropped one ~160 times a second, and a dropped arena's blocks were neither read back nor keyed by their
		// generation. pipe eyearenas <n> caps the table for an A/B.
		constexpr int max_arenas = 32;
		std::atomic<int> arena_cap{ max_arenas };
		std::atomic<std::uint64_t> arena_evictions{};
		std::unordered_set<const void*> arenas_logged; // under arena_lock: each arena logged once
		arena arenas[max_arenas];
		int arena_count{};
		constexpr UINT min_arena_size = 0x10000;

		constexpr UINT eye_buffer_size = 4u << 20;
		ComPtr<ID3D11Buffer> eye_buffer;
		ComPtr<ID3D11DeviceContext> eye_context;
		UINT eye_offset{};
		bool eye_buffer_discarded{};
		bool patching{}; // render thread, second eye only
		constant_patch patch;
		// (arena, first constant) -> first constant in eye_buffer, or ~0u = nothing to patch.
		std::unordered_map<std::uint64_t, UINT> patched_blocks;
		std::atomic<std::uint64_t> bindings_redirected{};
		std::atomic<std::uint64_t> blocks_patched{};
		std::atomic<std::uint64_t> eye_buffer_overflows{};
		std::atomic<unsigned> patch_windows{};
		std::atomic<float> readback_ms{};

		// Reading the arenas through their mapping crosses the bus (they live in GPU memory: 36 ms per
		// frame, 2026-10-25). After the first eye, the GPU copies each arena into a staging buffer
		// and the CPU reads that instead; the Map waits for the first eye's GPU work.
		struct readback
		{
			ComPtr<ID3D11Resource> arena;
			ComPtr<ID3D11Buffer> staging;
			const std::uint8_t* cpu{};
			UINT size{};
		};
		readback readbacks[max_arenas];
		int readback_count{};

		// Before the first eye: the job-written blocks it binds are complete, the render thread's own
		// blocks of eye 1 are not (eye 2 never binds those, it writes its own).
		void begin_readback()
		{
			arena current[max_arenas];
			int count{};
			{
				const std::lock_guard guard(arena_lock);
				count = arena_count;
				std::copy(arenas, arenas + count, current);
			}
			ComPtr<ID3D11Device> device;
			eye_context->GetDevice(&device);
			const ULONGLONG now = GetTickCount64();
			for (int i = 0; i < count; ++i)
			{
				readback& r = readbacks[i];
				if (now - current[i].last_map > arena_idle_ms)
				{
					r.arena.Reset();
					continue;
				}
				if (r.arena.Get() != current[i].buffer.Get() || !r.staging)
				{
					D3D11_BUFFER_DESC desc{};
					desc.ByteWidth = current[i].size;
					desc.Usage = D3D11_USAGE_STAGING;
					desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
					r.staging.Reset();
					if (FAILED(device->CreateBuffer(&desc, nullptr, &r.staging)))
					{
						r.arena = nullptr;
						continue;
					}
					r.arena = current[i].buffer;
					r.size = current[i].size;
				}
				eye_context->CopyResource(r.staging.Get(), r.arena.Get());
			}
			readback_count = count;
		}

		// After the first eye: the copies were queued before its draws, so this waits only for them.
		void map_readbacks()
		{
			for (int i = 0; i < readback_count; ++i)
			{
				readback& r = readbacks[i];
				D3D11_MAPPED_SUBRESOURCE mapped{};
				r.cpu = r.arena && r.staging && SUCCEEDED(original_map(eye_context.Get(), r.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))
					? static_cast<const std::uint8_t*>(mapped.pData) : nullptr;
			}
		}

		void end_readback()
		{
			for (int i = 0; i < readback_count; ++i)
			{
				if (readbacks[i].cpu)
				{
					eye_context->Unmap(readbacks[i].staging.Get(), 0);
					readbacks[i].cpu = nullptr;
				}
			}
		}

		// Which bindings carry camera data: scanned/patched per (stage, slot, size), render thread only.
		struct category
		{
			char stage{};
			UINT slot{};
			UINT bytes{};
			std::uint64_t scanned{};
			std::uint64_t patched{};
		};
		category categories[48];
		int category_count{};

		void count_category(char stage, UINT slot, UINT bytes, bool patched)
		{
			for (int i = 0; i < category_count; ++i)
			{
				category& c = categories[i];
				if (c.stage == stage && c.slot == slot && c.bytes == bytes)
				{
					++c.scanned;
					c.patched += patched ? 1 : 0;
					return;
				}
			}
			if (category_count < 48)
			{
				categories[category_count++] = { stage, slot, bytes, 1, patched ? 1u : 0u };
			}
		}

		// #39: second-eye bindings of an arena block after this render discarded the arena, which a copy made
		// before the discard would have answered with another block (the stray gun pieces); discard_fix keys
		// them apart (pipe eyefix).
		std::atomic<std::uint64_t> stale_after_discard{};
		std::atomic<bool> discard_fix{ true };
		// Research (#39, stray gun pieces in the second eye): arena maps with DISCARD inside each eye render.
		std::atomic<std::uint64_t> arena_discards_eye1{};
		std::atomic<std::uint64_t> arena_discards_eye2{};
		bool in_eye_render{}; // render thread: inside one of the eye renders

		bool note_map(ID3D11Resource* resource, void* data, bool discard)
		{
			const std::lock_guard guard(arena_lock);
			for (int i = 0; i < arena_count; ++i)
			{
				if (arenas[i].buffer.Get() == resource)
				{
					arenas[i].cpu = static_cast<const std::uint8_t*>(data);
					arenas[i].last_map = GetTickCount64();
					arenas[i].eye_discards += discard && in_eye_render ? 1u : 0u;
					return true;
				}
			}
			D3D11_RESOURCE_DIMENSION dimension{};
			resource->GetType(&dimension);
			if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER)
			{
				return false;
			}
			D3D11_BUFFER_DESC desc{};
			static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
			if ((desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) && desc.Usage == D3D11_USAGE_DYNAMIC && desc.ByteWidth >= min_arena_size
				&& resource != eye_buffer.Get())
			{
				const int cap = std::clamp(arena_cap.load(std::memory_order_relaxed), 1, max_arenas);
				int slot_index = arena_count;
				if (arena_count >= cap)
				{
					slot_index = 0;
					for (int i = 1; i < arena_count; ++i)
					{
						slot_index = arenas[i].last_map < arenas[slot_index].last_map ? i : slot_index;
					}
					++arena_evictions;
				}
				else
				{
					++arena_count;
				}
				arenas[slot_index] = { resource, static_cast<const std::uint8_t*>(data), desc.ByteWidth, GetTickCount64() };
				if (arenas_logged.insert(resource).second)
				{
					log::write("eye pass: constant arena %p, %u bytes (%d tracked)", static_cast<void*>(resource), desc.ByteWidth, arena_count);
				}
				return true;
			}
			return false;
		}

		// The start of an eye render: no arena discarded in it yet.
		void reset_eye_discards()
		{
			const std::lock_guard guard(arena_lock);
			for (int i = 0; i < arena_count; ++i)
			{
				arenas[i].eye_discards = 0;
			}
		}

		HRESULT STDMETHODCALLTYPE map_detour(ID3D11DeviceContext* c, ID3D11Resource* r, UINT s, D3D11_MAP type, UINT flags, D3D11_MAPPED_SUBRESOURCE* m)
		{
			const HRESULT hr = original_map(c, r, s, type, flags, m);
			if (SUCCEEDED(hr) && m && r && (type == D3D11_MAP_WRITE_NO_OVERWRITE || type == D3D11_MAP_WRITE_DISCARD))
			{
				const bool arena = note_map(r, m->pData, type == D3D11_MAP_WRITE_DISCARD);
				if (arena && type == D3D11_MAP_WRITE_DISCARD && in_eye_render)
				{
					++(patching ? arena_discards_eye2 : arena_discards_eye1);
				}
			}
			return hr;
		}

		// Returns the first constant of the eye copy in eye_buffer, or ~0u to keep the original binding.
		std::uint64_t block_key(ID3D11Buffer* buffer, UINT first)
		{
			return (reinterpret_cast<std::uintptr_t>(buffer) << 20) ^ first;
		}

		// The eye's copy of an arena block, or false when it holds no centre-camera data.
		// Flag 32: every view-projection built with the game's projection moves with the eye, including
		// the first-person (gun and arms) one, which is not a RenderView field (constant_patch). Applied
		// before the table so the world view-projection is not moved twice.
		std::atomic<bool> view_projection_rule{};
		std::atomic<std::uint64_t> view_projections_shifted{};
		std::atomic<std::uint64_t> per_view_blocks_shifted{};
		std::atomic<float> foreground_y_scale{};
		float frame_foreground_y{}; // render thread: the largest per-view y scale of this second eye
		std::atomic<std::uint64_t> foreground_y_at{};
		std::atomic<float> eye_shift_metres{};
		float projection_sx{};
		std::mutex projection_lock;
		float world_projection_copy[16]{}; // the world view's projection (RenderView +0x320), for stereo/aim_depth
		bool world_projection_valid{};
		float projection_sy{};
		// Research (pipe eyezoom): the second eye renders the same camera with this vertical FOV
		// (radians, 0 = off) instead of moving sideways: does the constant patch follow a zoom?
		std::atomic<float> zoom_test_fov{};
		bool zoom_active{}; // render thread, second eye of a zoom test
		// Magnified sights (stereo/scope): a third render from the sight. The gun and arms are drawn
		// with their own per-view block, which is blanked so they do not block the lens's view.
		bool scope_rendering{}; // render thread
		int glass_eye{};       // render thread: the eye render in progress (0 first, 1 second)
		float scope_y_scale{};  // cot(render FOV / 2) of the scope render
		std::atomic<std::uint64_t> scope_renders{};
		std::atomic<std::uint64_t> scope_hidden_blocks{};
		std::atomic<float> scope_ms{};

		float block_shift()
		{
			return zoom_active || scope_rendering ? 0.0f : eye_shift_metres.load(std::memory_order_relaxed);
		}

		// A per-view block (layout checked by shift_per_view_block) of neither world camera (the first
		// eye's, being replaced, or the scope's): another projection (the gun pass at 45 / 17 deg, the
		// first-person shadow view) or rows scaled by the gun size factor.
		bool foreground_block(const float* block)
		{
			const float* view = block + 0x30 / 4;
			const float right = std::sqrt(view[0] * view[0] + view[1] * view[1] + view[2] * view[2]);
			const float sy = block[0x70 / 4 + 5];
			const auto same_scale = [sy](float expected) { return expected > 0.0f && std::fabs(sy - expected) <= 0.01f * expected; };
			// #39: with life size through the gun pass's own FOV its rows are unit and, at gun_scale 1, its
			// projection is the world's; its camera is still the first-person one, in soldier space (the eye
			// ~1.6 m above the feet), where the world cameras sit at the level's coordinates.
			const float* camera = block + 0x140 / 4;
			const bool soldier_space = camera[0] * camera[0] + camera[1] * camera[1] + camera[2] * camera[2] < 4.0f * 4.0f;
			return std::fabs(right - 1.0f) > 1e-3f || !(same_scale(scope_y_scale) || same_scale(projection_sy)) || soldier_space;
		}

		// GPU time of each render (timestamp queries, read a few frames later without waiting):
		// 0 = before the first eye, 1 = after it, 2 = after the second eye, 3 = after the scope.
		struct gpu_frame
		{
			ComPtr<ID3D11Query> disjoint;
			ComPtr<ID3D11Query> stamps[4];
			bool issued{};
			bool scope{};
		};
		constexpr int gpu_frames = 4;
		gpu_frame gpu_ring[gpu_frames];
		int gpu_index{};
		std::atomic<float> gpu_eye_ms[3]{}; // first eye, second eye, scope
		ID3D11DeviceContext* gpu_context{};

		void gpu_stamp(int which)
		{
			gpu_frame& f = gpu_ring[gpu_index];
			if (gpu_context && f.stamps[which])
			{
				gpu_context->End(f.stamps[which].Get());
			}
		}

		void gpu_begin(ID3D11Device* device, ID3D11DeviceContext* context)
		{
			gpu_context = context;
			gpu_index = (gpu_index + 1) % gpu_frames;
			gpu_frame& f = gpu_ring[gpu_index];
			if (f.issued)
			{
				D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
				UINT64 t[4]{};
				bool ready = context->GetData(f.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
				for (int i = 0; ready && i < (f.scope ? 4 : 3); ++i)
				{
					ready = context->GetData(f.stamps[i].Get(), &t[i], sizeof(t[i]), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
				}
				if (ready && !disjoint.Disjoint && disjoint.Frequency)
				{
					const auto ms = [&](int a, int b) { return static_cast<float>(1000.0 * static_cast<double>(t[b] - t[a]) / static_cast<double>(disjoint.Frequency)); };
					gpu_eye_ms[0] = ms(0, 1);
					gpu_eye_ms[1] = ms(1, 2);
					gpu_eye_ms[2] = f.scope ? ms(2, 3) : 0.0f;
				}
				f.issued = false;
			}
			if (!f.disjoint)
			{
				D3D11_QUERY_DESC desc{ D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
				device->CreateQuery(&desc, &f.disjoint);
				desc.Query = D3D11_QUERY_TIMESTAMP;
				for (auto& stamp : f.stamps)
				{
					device->CreateQuery(&desc, &stamp);
				}
			}
			if (f.disjoint)
			{
				context->Begin(f.disjoint.Get());
				f.issued = true;
				f.scope = false;
			}
		}

		void gpu_end()
		{
			gpu_frame& f = gpu_ring[gpu_index];
			if (gpu_context && f.issued)
			{
				gpu_context->End(f.disjoint.Get());
			}
		}

		std::atomic<bool> scope_scissor_on{ true }; // pipe scopescissor: A/B the scissor
		std::atomic<std::uint64_t> scope_prepare_us{}; // worker: patching the scope's blocks
		std::atomic<std::uint64_t> scope_wait_us{};    // render thread: waiting for the worker after eye 2
		std::atomic<std::uint64_t> scope_render_us{};
		std::atomic<std::uint64_t> scope_compose_us{};

		// The scope camera's copy of a block (render thread for late blocks, the worker for the first
		// eye's): the gun's per-view blocks blanked, the world's camera values replaced from table.
		int patch_scope_block(const constant_patch& table, float* block, UINT count)
		{
			// Before the table: the gun's block can hold a value of the world camera's too (its position),
			// which would otherwise count as a change and leave the gun drawn.
			if (count == 32 && constant_patch::shift_per_view_block(block, count * 4, 0.0f) && foreground_block(block))
			{
				// Projection, view-projection and rotation-only view-projection zero: every vertex at w = 0.
				std::memset(block + 0x70 / 4, 0, 16 * sizeof(float));
				std::memset(block + 0xb0 / 4, 0, 32 * sizeof(float));
				++scope_hidden_blocks;
				return 1;
			}
			return table.apply(block, count * 4);
		}

		int patch_block(float* block, UINT count)
		{
			if (scope_rendering)
			{
				return patch_scope_block(patch, block, count);
			}
			int changed = 0;
			if (view_projection_rule.load(std::memory_order_relaxed) && projection_sx > 0.0f && projection_sy > 0.0f)
			{
				const int shifted = constant_patch::shift_view_projections(block, count * 4, projection_sx, projection_sy,
					block_shift());
				view_projections_shifted += static_cast<std::uint64_t>(shifted);
				changed += shifted;
			}
			changed += patch.apply(block, count * 4);
			// Per-view blocks of other cameras (the first-person camera the gun and arms are drawn
			// with) hold no RenderView value; they are recognised by their layout instead.
			if (changed == 0 && count == 32 && constant_patch::shift_per_view_block(block, count * 4, block_shift()))
			{
				++per_view_blocks_shifted;
				changed = 1;
				// The gun pass's own projection: its y scale is cot(fov/2), 45 degrees at the hip and
				// narrower while the game aims down the sights (camera_hook keeps the gun life size).
				// Other cameras share the layout (the first-person shadow view at 45, the world): the
				// narrowest of the frame is the gun's, published after the eye (frame_foreground_y).
				frame_foreground_y = std::fmax(frame_foreground_y, block[0x70 / 4 + 5]);
			}
			return changed;
		}

		// The block as the first eye saw it, from the read-back arenas (read only: the worker uses it too).
		bool read_back(ID3D11Buffer* buffer, UINT first, UINT count, float* block)
		{
			const std::uint8_t* cpu{};
			UINT size{};
			for (int i = 0; i < readback_count; ++i)
			{
				if (readbacks[i].arena.Get() == buffer)
				{
					cpu = readbacks[i].cpu;
					size = readbacks[i].size;
				}
			}
			const UINT bytes = count * 16;
			if (!cpu || first * 16 + bytes > size)
			{
				return false;
			}
			std::memcpy(block, cpu + first * 16, bytes);
			return true;
		}

		bool patched_copy(ID3D11Buffer* buffer, UINT first, UINT count, float* block)
		{
			return read_back(buffer, first, count, block) && patch_block(block, count) > 0;
		}

		// Blocks the first eye bound: the second eye replays the same draw lists, so they are patched
		// and uploaded in one go before it renders.
		struct used_block
		{
			ID3D11Buffer* buffer{};
			UINT first{};
			UINT count{};
		};
		std::vector<used_block> first_eye_blocks;
		bool collecting{};
		std::vector<std::uint8_t> upload;
		std::atomic<std::uint64_t> late_blocks{};
		std::atomic<std::uint64_t> late_patched{};
		std::atomic<bool> late_readback{ false };         // setting eye_late_readback (research, off: right-eye flashes)
		std::atomic<std::uint64_t> late_from_readback{}; // late blocks patched from the first eye's read-back
		// Research (eyecensus): this frame's first-person camera from the first eye's own blocks, against the fallback's.
		float frame_fg_camera[3]{};
		bool frame_fg_valid{};
		std::uint64_t fallback_current{}, fallback_other{}, fallback_unknown{}, fallback_other_soldier{};
		float fallback_worst{}, fallback_worst_soldier{};
		std::uint64_t late32_no_cpu{}, late32_patch_failed{}, late32_ok{}; // research (eyecensus): 32-register late blocks
		std::unordered_set<std::uint64_t> late_failed_keys; // research (eyecensus): late blocks whose patch failed, this render

		void prepare_eye_blocks()
		{
			upload.resize(eye_buffer_size);
			UINT used = 0;
			for (const used_block& b : first_eye_blocks)
			{
				if (!b.buffer || b.count == 0 || b.count > 4096)
				{
					continue;
				}
				const std::uint64_t key = block_key(b.buffer, b.first);
				if (patched_blocks.count(key))
				{
					continue;
				}
				const UINT aligned = (b.count * 16 + 255) & ~255u;
				UINT result = ~0u;
				if (used + aligned > eye_buffer_size)
				{
					++eye_buffer_overflows;
				}
				else if (patched_copy(b.buffer, b.first, b.count, reinterpret_cast<float*>(upload.data() + used)))
				{
					if (b.count == 32 && !frame_fg_valid)
					{
						alignas(16) float original[32 * 4];
						if (read_back(b.buffer, b.first, 32, original) && constant_patch::shift_per_view_block(original, 32 * 4, 0.0f) && foreground_block(original))
						{
							std::memcpy(frame_fg_camera, original + 0x140 / 4, sizeof(frame_fg_camera));
							frame_fg_valid = true;
						}
					}
					result = used / 16;
					used += aligned;
					++blocks_patched;
				}
				patched_blocks.emplace(key, result);
			}
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (used && SUCCEEDED(original_map(eye_context.Get(), eye_buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
			{
				std::memcpy(mapped.pData, upload.data(), used);
				eye_context->Unmap(eye_buffer.Get(), 0);
				eye_buffer_discarded = true;
			}
			eye_offset = used;
		}

		// The arenas live in GPU memory mapped over the bus: streaming loads (SSE4.1) read whole lines.
		bool copy_guarded(void* target, const void* source, std::size_t size)
		{
			__try
			{
				const auto* from = static_cast<const __m128i*>(source);
				auto* to = static_cast<__m128i*>(target);
				for (std::size_t i = 0; i < size / 16; ++i)
				{
					to[i] = _mm_stream_load_si128(const_cast<__m128i*>(from + i));
				}
				return true;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				return false;
			}
		}

		// An arena block through its CPU mapping (slow memory: a few blocks per frame only), for extra_mesh.
		bool read_arena_block(ID3D11Buffer* buffer, UINT first, UINT count, float* out)
		{
			const std::uint8_t* cpu{};
			UINT size{};
			{
				const std::lock_guard guard(arena_lock);
				for (int i = 0; i < arena_count; ++i)
				{
					if (arenas[i].buffer.Get() == buffer)
					{
						cpu = arenas[i].cpu;
						size = arenas[i].size;
					}
				}
			}
			const std::size_t bytes = static_cast<std::size_t>(count) * 16;
			return cpu && static_cast<std::size_t>(first) * 16 + bytes <= size && copy_guarded(out, cpu + first * 16, bytes);
		}

		UINT eye_block(ID3D11Buffer* buffer, UINT first, UINT count)
		{
			if (!buffer || count == 0 || count > 4096)
			{
				return ~0u;
			}
			// #39: after this render discarded the arena, an offset holds a block written since then, not the one the
			// first eye bound there: the copies made before (prepared from the first eye, or cached earlier in this
			// render) must not answer it. The discards are part of the key (none: the prepared keys).
			unsigned discards = 0;
			{
				const std::lock_guard guard(arena_lock);
				for (int i = 0; i < arena_count; ++i)
				{
					if (arenas[i].buffer.Get() == buffer)
					{
						discards = arenas[i].eye_discards;
					}
				}
			}
			const std::uint64_t plain_key = block_key(buffer, first);
			if (discards && patched_blocks.count(plain_key))
			{
				++stale_after_discard;
			}
			const std::uint64_t key = discard_fix.load(std::memory_order_relaxed) ? plain_key ^ (static_cast<std::uint64_t>(discards & 0xf) << 60) : plain_key;
			if (const auto found = patched_blocks.find(key); found != patched_blocks.end())
			{
				return found->second;
			}
			// Not bound by the first eye: the render thread wrote it during this render, still with the
			// centre camera (monitor check of the image, 2026-10-25). Only the arena's own mapping has
			// it, so it is read there (slow memory, but few blocks) and uploaded on its own.
			++late_blocks;
			const std::uint8_t* cpu{};
			UINT size{};
			{
				const std::lock_guard guard(arena_lock);
				for (int i = 0; i < arena_count; ++i)
				{
					if (arenas[i].buffer.Get() == buffer)
					{
						cpu = arenas[i].cpu;
						size = arenas[i].size;
					}
				}
			}
			const UINT bytes = count * 16;
			const UINT aligned = (bytes + 255) & ~255u;
			UINT result = ~0u;
			alignas(16) static float block[4096 * 4];
			const bool read = cpu && first * 16 + bytes <= size && copy_guarded(block, cpu + first * 16, bytes);
			bool patched_late = read && patch_block(block, count) > 0;
			// Flicker (the second-eye stray): a per-view block the game's jobs wrote before the first eye, bound only by the
			// second eye, is not in the arena's current mapping (it never shows a camera there, not even after the render),
			// but the first eye's read-back holds it. Without it the whole gun of that frame keeps the first eye's camera.
			if (!patched_late && count == 32 && late_readback.load(std::memory_order_relaxed) && read_back(buffer, first, count, block)
				&& [&] {
					if (constant_patch::shift_per_view_block(block, 32 * 4, 0.0f) && foreground_block(block))
					{
						if (!frame_fg_valid)
						{
							++fallback_unknown;
						}
						else
						{
							const float* c = block + 0x140 / 4;
							const float dx = c[0] - frame_fg_camera[0], dy = c[1] - frame_fg_camera[1], dz = c[2] - frame_fg_camera[2];
							const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
							fallback_worst = std::max(fallback_worst, distance);
							++(distance < 1e-3f ? fallback_current : fallback_other);
							if (distance >= 1e-3f && c[0] * c[0] + c[1] * c[1] + c[2] * c[2] < 16.0f)
							{
								++fallback_other_soldier;
								fallback_worst_soldier = std::max(fallback_worst_soldier, distance);
							}
						}
					}
					return true;
				}()
				&& patch_block(block, count) > 0)
			{
				patched_late = true;
				++late_from_readback;
			}
			if (count == 32 && !scope_rendering)
			{
				++(!read ? late32_no_cpu : !patched_late ? late32_patch_failed : late32_ok);
			}
			if (!patched_late)
			{
				late_failed_keys.insert(key);
			}
			if (patched_late)
			{
				D3D11_MAPPED_SUBRESOURCE mapped{};
				const D3D11_MAP type = eye_buffer_discarded ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD;
				if (eye_offset + aligned > eye_buffer_size)
				{
					++eye_buffer_overflows;
				}
				else if (SUCCEEDED(original_map(eye_context.Get(), eye_buffer.Get(), 0, type, 0, &mapped)))
				{
					eye_buffer_discarded = true;
					std::memcpy(static_cast<std::uint8_t*>(mapped.pData) + eye_offset, block, bytes);
					eye_context->Unmap(eye_buffer.Get(), 0);
					result = eye_offset / 16;
					eye_offset += aligned;
					++late_patched;
				}
			}
			patched_blocks.emplace(key, result);
			return result;
		}

		// Rewrites one binding call for the second eye; false when nothing changed.
		// eyeprobe: bindings of one first-eye render, then the arenas read back from the GPU.
		struct binding
		{
			char stage{};
			UINT slot{};
			ID3D11Buffer* buffer{};
			UINT first{};
			UINT count{};
		};
		std::vector<binding> probe_bindings;
		std::atomic<bool> probing{};
		std::atomic<bool> probe_requested{};
		std::atomic<bool> probe_second_requested{}; // eyeprobe2: record the second eye instead
		std::string probe_prefix;
		std::string probe_result;
		HANDLE probe_done{};

		// Research (pipe eyepoison): one binding category gets an all-zero block in the second eye, to see
		// which constants draw what.
		std::atomic<char> poison_stage{};
		std::atomic<UINT> poison_slot{};
		std::atomic<UINT> poison_bytes{};
		ComPtr<ID3D11Buffer> poison_buffer;

		bool redirect(char stage, UINT start, UINT count, ID3D11Buffer* const* buffers, const UINT* first, const UINT* number,
			ID3D11Buffer** out_buffers, UINT* out_first, UINT* out_number)
		{
			if (!patching || !buffers || !first || !number || count > D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT)
			{
				return false;
			}
			bool changed = false;
			for (UINT i = 0; i < count; ++i)
			{
				out_buffers[i] = buffers[i];
				out_first[i] = first[i];
				out_number[i] = number[i];
				if (poison_buffer && stage == poison_stage.load(std::memory_order_relaxed) && start + i == poison_slot.load(std::memory_order_relaxed)
					&& (poison_bytes.load(std::memory_order_relaxed) == 0 || number[i] * 16 == poison_bytes.load(std::memory_order_relaxed)))
				{
					out_buffers[i] = poison_buffer.Get();
					out_first[i] = 0;
					changed = true;
					continue;
				}
				const UINT moved = eye_block(buffers[i], first[i], number[i]);
				count_category(stage, start + i, number[i] * 16, moved != ~0u);
				if (moved != ~0u)
				{
					if (probing.load(std::memory_order_relaxed) && probe_bindings.size() < 20000)
					{
						probe_bindings.push_back({ 'R', start + i, eye_buffer.Get(), moved, number[i] });
					}
					out_buffers[i] = eye_buffer.Get();
					out_first[i] = moved;
					changed = true;
					++bindings_redirected;
				}
			}
			return changed;
		}

		template <set_constant_buffers1_t* original, char stage>
		void set_redirected(ID3D11DeviceContext* c, UINT s, UINT n, ID3D11Buffer* const* b, const UINT* f, const UINT* k)
		{
			ID3D11Buffer* buffers[D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT];
			UINT first[D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT];
			UINT number[D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT];
			if (redirect(stage, s, n, b, f, k, buffers, first, number))
			{
				(*original)(c, s, n, buffers, first, number);
				return;
			}
			(*original)(c, s, n, b, f, k);
		}
		bool binding_hooks_tried{};

		// Research (#177, pipe scopecensus): draws of the scope render whose vertex shader reads no redirected block, so
		// they keep the first eye's camera. 0 off, 1 count the next scope render, 2 counting, 3 done; hide: skip them there.
		struct census_entry
		{
			std::uintptr_t shader{};
			std::uintptr_t pixel{};
			UINT draws{};
			UINT unpatched{};
			UINT indices{};
			UINT sizes[4]{}; // bytes of the constant blocks bound at slots 0-3 (last unpatched draw)
		};
		std::atomic<int> census_state{};
		std::atomic<bool> census_hide{};
		std::uint64_t census_hidden{};
		std::vector<census_entry> census;
		std::string census_text;
		HANDLE census_done{};

		// Research (flicker, pipe eyeleak): first-eye draws that still read the eye pass's own patched buffer (bound in the
		// second eye or the scope render and never rebound by the game). Counted while armed, per vertex shader.
		std::atomic<bool> leak_watch{};
		std::uint64_t leak_frames{}, leak_draws{}, leak_checked{};
		std::uint64_t leak_frame_seen{};
		std::uint64_t leak_render_index{}; // render thread: moves on at each first-eye render
		struct leak_entry
		{
			std::uintptr_t shader{};
			std::uint64_t draws{};
			UINT stage_slots{}; // bit per slot: VS 0-3 low nibble, PS 0-3 high nibble
		};
		std::vector<leak_entry> leaks;
		std::mutex leak_lock;

		void check_eye1_leak(ID3D11DeviceContext* c)
		{
			if (!leak_watch.load(std::memory_order_relaxed) || !in_eye_render || patching || scope_rendering || glass_eye != 0 || !eye_buffer)
			{
				return;
			}
			ComPtr<ID3D11DeviceContext1> c1;
			if (FAILED(c->QueryInterface(IID_PPV_ARGS(&c1))))
			{
				return;
			}
			ID3D11Buffer* vs[4]{};
			ID3D11Buffer* ps[4]{};
			c->VSGetConstantBuffers(0, 4, vs);
			c->PSGetConstantBuffers(0, 4, ps);
			UINT slots = 0;
			for (int i = 0; i < 4; ++i)
			{
				slots |= (vs[i] == eye_buffer.Get() ? 1u : 0u) << i;
				slots |= (ps[i] == eye_buffer.Get() ? 1u : 0u) << (4 + i);
				if (vs[i]) vs[i]->Release();
				if (ps[i]) ps[i]->Release();
			}
			++leak_checked;
			if (!slots)
			{
				return;
			}
			++leak_draws;
			if (leak_frame_seen != leak_render_index)
			{
				leak_frame_seen = leak_render_index;
				++leak_frames;
			}
			ComPtr<ID3D11VertexShader> shader;
			c->VSGetShader(&shader, nullptr, nullptr);
			const auto key = reinterpret_cast<std::uintptr_t>(shader.Get());
			const std::lock_guard guard(leak_lock);
			auto found = std::find_if(leaks.begin(), leaks.end(), [&](const leak_entry& e) { return e.shader == key; });
			if (found == leaks.end() && leaks.size() < 256)
			{
				leaks.push_back({ key, 0, 0 });
				found = leaks.end() - 1;
			}
			if (found != leaks.end())
			{
				++found->draws;
				found->stage_slots |= slots;
			}
		}

		// Research (flicker, pipe eyecensus): over several second-eye renders, per vertex/pixel shader pair, which of the
		// vertex-shader blocks at slots 0-3 were redirected to patched copies. A pair seen with different outcomes is a
		// draw the patch catches some frames and misses in others: drawn then with the first eye's camera.
		struct outcome_entry
		{
			std::uintptr_t vs{};
			std::uintptr_t ps{};
			UINT masks[4]{};      // bit i: slot i redirected; bit 4+i: slot i bound
			std::uint64_t counts[4]{};
			UINT sizes[4]{};
			std::uint64_t render_seen{};
			UINT cur_draws{}, cur_missed{}; // this render: draws, draws with no redirected slot
			UINT min_draws{ ~0u }, max_draws{}, min_missed{ ~0u }, max_missed{};
			std::uint64_t renders{}, renders_missed{};
			std::uint64_t fg_missed{};

			void close()
			{
				if (!cur_draws)
				{
					return;
				}
				++renders;
				renders_missed += cur_missed ? 1 : 0;
				min_draws = std::min(min_draws, cur_draws);
				max_draws = std::max(max_draws, cur_draws);
				min_missed = std::min(min_missed, cur_missed);
				max_missed = std::max(max_missed, cur_missed);
				cur_draws = cur_missed = 0;
			}
		};
		std::atomic<int> eye_census_renders{}; // renders left to count
		// Second-eye draws whose 512-byte block at VS slot 2 was not redirected, by what the first eye's copy holds.
		std::uint64_t census_slot2_missed{}, census_no_copy{}, census_bad_layout{}, census_world_layout{}, census_foreground{};
		std::uint64_t census_fg_renders{}, census_fg_max{}, census_fg_this{};
		// The first-person misses, by what eye_block's lookup holds for them.
		std::uint64_t census_fg_late{}, census_fg_draw_valid{}, census_fg_draw_foreground{};
		std::vector<std::pair<ID3D11Buffer*, UINT>> census_fg_blocks; // this render's missed first-person blocks
		std::uint64_t census_after_checked{}, census_after_valid{}, census_after_foreground{};
		std::uint64_t census_fg_discarded{}, census_fg_plain_ok{}, census_fg_plain_failed{}, census_fg_keyed_ok{}, census_fg_keyed_failed{}, census_fg_absent{};
		UINT census_fg_render_hist[6]{}; // renders with 0, 1, 2-4, 5-16, 17-64, more foreground misses
		std::uint64_t eye_census_render{};
		std::vector<outcome_entry> eye_census;
		std::mutex eye_census_lock;

		void eye_census_draw(ID3D11DeviceContext* c)
		{
			if (eye_census_renders.load(std::memory_order_relaxed) <= 0 || !patching || scope_rendering || !in_eye_render)
			{
				return;
			}
			ComPtr<ID3D11DeviceContext1> c1;
			if (FAILED(c->QueryInterface(IID_PPV_ARGS(&c1))))
			{
				return;
			}
			ID3D11Buffer* buffers[4]{};
			UINT first[4]{}, number[4]{};
			c1->VSGetConstantBuffers1(0, 4, buffers, first, number);
			UINT mask = 0;
			UINT sizes[4]{};
			for (int i = 0; i < 4; ++i)
			{
				if (buffers[i])
				{
					mask |= 1u << (4 + i);
					mask |= (buffers[i] == eye_buffer.Get() ? 1u : 0u) << i;
					sizes[i] = number[i] * 16;
				}
			}
			bool foreground_missed = false;
			if (buffers[2] && buffers[2] != eye_buffer.Get() && number[2] == 32)
			{
				++census_slot2_missed;
				alignas(16) float block[32 * 4];
				if (!read_back(buffers[2], first[2], 32, block))
				{
					++census_no_copy;
				}
				else if (!constant_patch::shift_per_view_block(block, 32 * 4, 0.0f))
				{
					++census_bad_layout;
				}
				else if (foreground_block(block))
				{
					++census_foreground;
					++census_fg_this;
					foreground_missed = true;
					unsigned discards = 0;
					{
						const std::lock_guard guard(arena_lock);
						for (int i = 0; i < arena_count; ++i)
						{
							if (arenas[i].buffer.Get() == buffers[2])
							{
								discards = arenas[i].eye_discards;
							}
						}
					}
					census_fg_discarded += discards ? 1 : 0;
					const std::uint64_t plain = block_key(buffers[2], first[2]);
					census_fg_late += late_failed_keys.count(plain) ? 1 : 0;
					if (census_fg_blocks.size() < 512)
					{
						census_fg_blocks.emplace_back(buffers[2], first[2]);
					}
					alignas(16) float now_block[32 * 4];
					if (read_arena_block(buffers[2], first[2], 32, now_block) && constant_patch::shift_per_view_block(now_block, 32 * 4, 0.0f))
					{
						++census_fg_draw_valid;
						census_fg_draw_foreground += foreground_block(now_block) ? 1 : 0;
					}
					const auto p = patched_blocks.find(plain);
					const auto k = patched_blocks.find(plain ^ (static_cast<std::uint64_t>(discards & 0xf) << 60));
					if (p == patched_blocks.end() && k == patched_blocks.end())
					{
						++census_fg_absent;
					}
					if (p != patched_blocks.end())
					{
						++(p->second == ~0u ? census_fg_plain_failed : census_fg_plain_ok);
					}
					if (discards && k != patched_blocks.end())
					{
						++(k->second == ~0u ? census_fg_keyed_failed : census_fg_keyed_ok);
					}
				}
				else
				{
					++census_world_layout;
				}
			}
			for (ID3D11Buffer* b : buffers)
			{
				if (b)
				{
					b->Release();
				}
			}
			ComPtr<ID3D11VertexShader> vs;
			ComPtr<ID3D11PixelShader> ps;
			c->VSGetShader(&vs, nullptr, nullptr);
			c->PSGetShader(&ps, nullptr, nullptr);
			const auto v = reinterpret_cast<std::uintptr_t>(vs.Get());
			const auto p = reinterpret_cast<std::uintptr_t>(ps.Get());
			const std::lock_guard guard(eye_census_lock);
			auto found = std::find_if(eye_census.begin(), eye_census.end(), [&](const outcome_entry& e) { return e.vs == v && e.ps == p; });
			if (found == eye_census.end())
			{
				if (eye_census.size() >= 2048)
				{
					return;
				}
				eye_census.push_back({ v, p });
				found = eye_census.end() - 1;
			}
			outcome_entry& e = *found;
			for (int i = 0; i < 4; ++i)
			{
				if (e.counts[i] == 0 || e.masks[i] == mask)
				{
					e.masks[i] = mask;
					++e.counts[i];
					if (e.counts[i] == 1)
					{
						std::copy(std::begin(sizes), std::end(sizes), e.sizes);
					}
					break;
				}
			}
			if (e.render_seen != eye_census_render)
			{
				e.close();
				e.render_seen = eye_census_render;
			}
			++e.cur_draws;
			e.cur_missed += (mask & 0xf) == 0 && (mask & 0xf0) ? 1 : 0;
			e.fg_missed += foreground_missed ? 1 : 0;
		}

		void eye_census_render_end()
		{
			for (const auto& [buffer, first] : census_fg_blocks)
			{
				alignas(16) float after[32 * 4];
				++census_after_checked;
				if (read_arena_block(buffer, first, 32, after) && constant_patch::shift_per_view_block(after, 32 * 4, 0.0f))
				{
					++census_after_valid;
					census_after_foreground += foreground_block(after) ? 1 : 0;
				}
			}
			census_fg_blocks.clear();
			const std::uint64_t n = census_fg_this;
			census_fg_renders += n ? 1 : 0;
			census_fg_max = std::max(census_fg_max, n);
			++census_fg_render_hist[n == 0 ? 0 : n == 1 ? 1 : n <= 4 ? 2 : n <= 16 ? 3 : n <= 64 ? 4 : 5];
			census_fg_this = 0;
		}

		// True when the draw should be skipped (hide mode, unpatched).
		bool scope_census_draw(ID3D11DeviceContext* c, UINT count)
		{
			const bool hide = census_hide.load(std::memory_order_relaxed);
			const int state = census_state.load(std::memory_order_relaxed);
			if (!scope_rendering || (!hide && state != 2))
			{
				return false;
			}
			ID3D11Buffer* buffers[4]{};
			UINT first[4]{}, number[4]{};
			ComPtr<ID3D11DeviceContext1> c1;
			if (FAILED(c->QueryInterface(IID_PPV_ARGS(&c1))))
			{
				return false;
			}
			c1->VSGetConstantBuffers1(0, 4, buffers, first, number);
			bool any = false, redirected = false;
			for (int i = 0; i < 4; ++i)
			{
				if (buffers[i])
				{
					any = true;
					redirected = redirected || buffers[i] == eye_buffer.Get();
				}
			}
			const bool unpatched = any && !redirected;
			if (state == 2)
			{
				ComPtr<ID3D11VertexShader> vs;
				ComPtr<ID3D11PixelShader> ps;
				c->VSGetShader(&vs, nullptr, nullptr);
				c->PSGetShader(&ps, nullptr, nullptr);
				const auto key = reinterpret_cast<std::uintptr_t>(vs.Get());
				auto found = std::find_if(census.begin(), census.end(), [&](const census_entry& e) { return e.shader == key; });
				if (found == census.end() && census.size() < 512)
				{
					census.push_back({ key, reinterpret_cast<std::uintptr_t>(ps.Get()) });
					found = census.end() - 1;
				}
				if (found != census.end())
				{
					++found->draws;
					if (unpatched)
					{
						++found->unpatched;
						found->indices += count;
						for (int i = 0; i < 4; ++i)
						{
							found->sizes[i] = buffers[i] ? number[i] * 16 : 0;
						}
					}
				}
			}
			for (ID3D11Buffer* b : buffers)
			{
				if (b)
				{
					b->Release();
				}
			}
			if (hide && unpatched)
			{
				++census_hidden;
				return true;
			}
			return false;
		}

		void scope_census_begin()
		{
			int expected = 1;
			if (census_state.compare_exchange_strong(expected, 2))
			{
				census.clear();
			}
		}

		void scope_census_end()
		{
			if (census_state.load() != 2)
			{
				return;
			}
			std::sort(census.begin(), census.end(), [](const census_entry& a, const census_entry& b) { return a.unpatched > b.unpatched; });
			std::string text = "scope census: vertex shaders of one scope render; unpatched = draws whose VS blocks (slots 0-3) were none redirected\n";
			for (const census_entry& e : census)
			{
				if (e.unpatched == 0)
				{
					continue;
				}
				char line[200];
				std::snprintf(line, sizeof(line), "vs %p ps %p draws %u unpatched %u indices %u blocks %u %u %u %u\n", reinterpret_cast<void*>(e.shader),
					reinterpret_cast<void*>(e.pixel), e.draws, e.unpatched, e.indices, e.sizes[0], e.sizes[1], e.sizes[2], e.sizes[3]);
				text += line;
			}
			UINT all = 0, patched_draws = 0;
			for (const census_entry& e : census)
			{
				all += e.draws;
				patched_draws += e.draws - e.unpatched;
			}
			text += "draws " + std::to_string(all) + ", with a redirected block or none bound " + std::to_string(patched_draws) + "\n";
			census_text = std::move(text);
			census_state = 3;
			if (census_done)
			{
				SetEvent(census_done);
			}
		}


		void record(char stage, UINT start, UINT count, ID3D11Buffer* const* buffers, const UINT* first, const UINT* number)
		{
			if (collecting && buffers && first && number)
			{
				for (UINT i = 0; i < count; ++i)
				{
					first_eye_blocks.push_back({ buffers[i], first[i], number[i] });
				}
			}
			if (!probing.load(std::memory_order_relaxed))
			{
				return;
			}
			for (UINT i = 0; i < count && probe_bindings.size() < 20000; ++i)
			{
				probe_bindings.push_back({ stage, start + i, buffers ? buffers[i] : nullptr, first ? first[i] : 0, number ? number[i] : 0 });
			}
		}

		void STDMETHODCALLTYPE vs_set_constant_buffers_detour(ID3D11DeviceContext* c, UINT s, UINT n, ID3D11Buffer* const* b)
		{
			record('v', s, n, b, nullptr, nullptr);
			extra_mesh::on_vs_bindings(s, n, b, nullptr, nullptr);
			original_vs_set_constant_buffers(c, s, n, b);
		}

		void STDMETHODCALLTYPE ps_set_constant_buffers_detour(ID3D11DeviceContext* c, UINT s, UINT n, ID3D11Buffer* const* b)
		{
			record('p', s, n, b, nullptr, nullptr);
			extra_mesh::on_ps_bindings(s, n, b, nullptr, nullptr);
			original_ps_set_constant_buffers(c, s, n, b);
		}

		// Research (pipe eyeskip): draws [skip_from, skip_to) of the second eye are not issued.
		std::atomic<UINT> skip_from{};
		std::atomic<UINT> skip_to{};
		UINT eye2_draws{};

		// Research (pipe eyehide): draws with these pixel shaders are not issued in either eye; "eyehide
		// plain" skips every non-indexed draw, "eyehide list" reports the non-indexed draws of the last
		// first-eye render (pixel shader, vertex count, draws).
		constexpr int hide_shader_count = 64;
		std::atomic<std::uintptr_t> hide_shaders[hide_shader_count]{};
		std::atomic<bool> hide_plain{};
		struct plain_draw
		{
			std::uintptr_t shader{};
			UINT vertices{};
			UINT draws{};
		};
		std::mutex plain_lock;
		std::vector<plain_draw> plain_draws;      // the render being recorded
		std::vector<plain_draw> plain_draws_last; // the last complete first-eye render

		std::atomic<bool> hide_null{}; // eyehide null: draws without a pixel shader (depth/stencil only)

		bool shader_hidden(ID3D11DeviceContext* c)
		{
			const bool by_null = hide_null.load(std::memory_order_relaxed);
			if (!in_eye_render || (!hide_shaders[0].load(std::memory_order_relaxed) && !by_null))
			{
				return false;
			}
			ComPtr<ID3D11PixelShader> shader;
			c->PSGetShader(&shader, nullptr, nullptr);
			const auto bound = reinterpret_cast<std::uintptr_t>(shader.Get());
			if (by_null && !bound)
			{
				return true;
			}
			for (const std::atomic<std::uintptr_t>& hidden : hide_shaders)
			{
				const std::uintptr_t value = hidden.load(std::memory_order_relaxed);
				if (!value)
				{
					break;
				}
				if (bound && value == bound)
				{
					return true;
				}
			}
			return false;
		}

		bool skip_plain_draw(ID3D11DeviceContext* c, UINT vertices)
		{
			if (!in_eye_render)
			{
				return false;
			}
			if (!patching)
			{
				ComPtr<ID3D11PixelShader> shader;
				c->PSGetShader(&shader, nullptr, nullptr);
				const auto bound = reinterpret_cast<std::uintptr_t>(shader.Get());
				const std::lock_guard guard(plain_lock);
				auto found = std::find_if(plain_draws.begin(), plain_draws.end(), [&](const plain_draw& d) { return d.shader == bound && d.vertices == vertices; });
				if (found == plain_draws.end() && plain_draws.size() < 256)
				{
					plain_draws.push_back({ bound, vertices, 1 });
				}
				else if (found != plain_draws.end())
				{
					++found->draws;
				}
			}
			return hide_plain.load(std::memory_order_relaxed) || shader_hidden(c);
		}

		void note_exposure_draw(ID3D11DeviceContext* c);

		void STDMETHODCALLTYPE draw_detour(ID3D11DeviceContext* c, UINT vertices, UINT start)
		{
			if (skip_plain_draw(c, vertices) || scope_census_draw(c, vertices))
			{
				return;
			}
			check_eye1_leak(c);
			eye_census_draw(c);
			muzzle_quads::note_plain(c, vertices, 1, start, 0);
			original_draw(c, vertices, start);
			note_exposure_draw(c);
		}

		// #65 research: the indirect draws (GPU-driven particles?), counted by the flash survey.
		constexpr int draw_indexed_instanced_indirect_slot = 39;
		constexpr int draw_instanced_indirect_slot = 40;
		using draw_indirect_t = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Buffer*, UINT);
		draw_indirect_t original_draw_indexed_instanced_indirect{};
		draw_indirect_t original_draw_instanced_indirect{};

		void STDMETHODCALLTYPE draw_indexed_instanced_indirect_detour(ID3D11DeviceContext* c, ID3D11Buffer* args, UINT offset)
		{
			muzzle_quads::note_indirect(c, true);
			original_draw_indexed_instanced_indirect(c, args, offset);
		}

		void STDMETHODCALLTYPE draw_instanced_indirect_detour(ID3D11DeviceContext* c, ID3D11Buffer* args, UINT offset)
		{
			muzzle_quads::note_indirect(c, false);
			original_draw_instanced_indirect(c, args, offset);
		}

		void STDMETHODCALLTYPE draw_instanced_detour(ID3D11DeviceContext* c, UINT vertices, UINT instances, UINT start, UINT first)
		{
			if (skip_plain_draw(c, vertices) || scope_census_draw(c, vertices))
			{
				return;
			}
			check_eye1_leak(c);
			eye_census_draw(c);
			muzzle_quads::note_plain(c, vertices, instances, start, first);
			original_draw_instanced(c, vertices, instances, start, first);
			note_exposure_draw(c);
		}

		bool skip_draw(ID3D11DeviceContext* c)
		{
			if (shader_hidden(c))
			{
				if (patching)
				{
					++eye2_draws;
				}
				return true;
			}
			if (!patching)
			{
				return false;
			}
			const UINT index = eye2_draws++;
			return index >= skip_from.load(std::memory_order_relaxed) && index < skip_to.load(std::memory_order_relaxed);
		}

		// sight_reticle (#39): with the zoom mesh shown the game draws an optic's reticle as one quad at the lens
		// (6 indices, stencil reference 2, the frame's last draw), and its pixel shader places the picture by
		// the pixel's position times the inverse screen size of the per-view block: at the screen's centre.
		// So the reticle follows the head. Drawn with a copy of that block whose inverse size puts the anchor
		// on the sight line, it stays on the sight, the same in both eyes (re/notes/weapon.md).
		constexpr UINT reticle_indices = 6;
		constexpr UINT reticle_stencil = 2;
		std::atomic<bool> reticle_valid{};
		std::atomic<float> reticle_tan[2]{};     // the sight line in the rendered eye's view space: x/-z, y/-z
		std::atomic<int> reticle_forced{};       // research: 1 = reticle_forced_tan instead
		std::atomic<float> reticle_forced_tan[2]{};
		std::atomic<std::uint64_t> reticle_draws{};
		std::atomic<std::uint64_t> reticle_moved{};

		// Research (pipe "reticle dump <file>"): every indexed draw of one first-eye render that has the
		// stencil test on, with its depth-stencil, blend, scissor and viewport state.
		std::atomic<int> state_dump{}; // 1 = armed, 2 = collecting, 3 = done
		std::mutex state_dump_lock;
		std::vector<std::string> state_dump_lines;
		UINT state_dump_index{};

		void begin_state_dump()
		{
			int armed = 1;
			if (state_dump.compare_exchange_strong(armed, 2))
			{
				const std::lock_guard guard(state_dump_lock);
				state_dump_lines.clear();
				state_dump_index = 0;
			}
		}

		void end_state_dump()
		{
			int running = 2;
			state_dump.compare_exchange_strong(running, 3);
		}

		void dump_draw_state(ID3D11DeviceContext* c, UINT count, UINT start)
		{
			if (state_dump.load(std::memory_order_relaxed) != 2 || !in_eye_render)
			{
				return;
			}
			const UINT index = state_dump_index++;
			ComPtr<ID3D11DepthStencilState> state;
			UINT reference = 0;
			c->OMGetDepthStencilState(&state, &reference);
			D3D11_DEPTH_STENCIL_DESC d{};
			if (state)
			{
				state->GetDesc(&d);
			}
			if (!state || !d.StencilEnable)
			{
				return;
			}
			ComPtr<ID3D11BlendState> blend;
			float factor[4]{};
			UINT mask = 0;
			c->OMGetBlendState(&blend, factor, &mask);
			D3D11_BLEND_DESC b{};
			if (blend)
			{
				blend->GetDesc(&b);
			}
			ComPtr<ID3D11RasterizerState> raster;
			c->RSGetState(&raster);
			D3D11_RASTERIZER_DESC r{};
			if (raster)
			{
				raster->GetDesc(&r);
			}
			D3D11_VIEWPORT viewport{};
			UINT viewports = 1;
			c->RSGetViewports(&viewports, &viewport);
			D3D11_RECT scissor{};
			UINT scissors = 1;
			c->RSGetScissorRects(&scissors, &scissor);
			ComPtr<ID3D11PixelShader> shader;
			c->PSGetShader(&shader, nullptr, nullptr);
			ComPtr<ID3D11RenderTargetView> target;
			ComPtr<ID3D11DepthStencilView> depth;
			c->OMGetRenderTargets(1, &target, &depth);
			char text[512];
			std::snprintf(text, sizeof(text),
				"%u idx %u start %u ps %p rtv %p dsv %p | ref %u depth en %d write %d func %d | stencil rmask %02x wmask %02x front func %d pass %d fail %d zfail %d back func %d pass %d"
				" | blend %d src %d dst %d op %d wm %x | cull %d scissor %d (%ld %ld %ld %ld) | vp %.0f %.0f %.0f %.0f z %.3f %.3f",
				index, count, start, static_cast<void*>(shader.Get()), static_cast<void*>(target.Get()), static_cast<void*>(depth.Get()), reference, d.DepthEnable ? 1 : 0,
				static_cast<int>(d.DepthWriteMask), static_cast<int>(d.DepthFunc), d.StencilReadMask, d.StencilWriteMask, static_cast<int>(d.FrontFace.StencilFunc),
				static_cast<int>(d.FrontFace.StencilPassOp), static_cast<int>(d.FrontFace.StencilFailOp), static_cast<int>(d.FrontFace.StencilDepthFailOp),
				static_cast<int>(d.BackFace.StencilFunc), static_cast<int>(d.BackFace.StencilPassOp), b.RenderTarget[0].BlendEnable ? 1 : 0,
				static_cast<int>(b.RenderTarget[0].SrcBlend), static_cast<int>(b.RenderTarget[0].DestBlend), static_cast<int>(b.RenderTarget[0].BlendOp),
				static_cast<unsigned>(b.RenderTarget[0].RenderTargetWriteMask), static_cast<int>(r.CullMode), r.ScissorEnable ? 1 : 0, scissor.left, scissor.top, scissor.right,
				scissor.bottom, viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height, viewport.MinDepth, viewport.MaxDepth);
			const std::lock_guard guard(state_dump_lock);
			if (state_dump_lines.size() < 4000)
			{
				state_dump_lines.emplace_back(text);
			}
		}

		// The reticle's quad: 6 indices, blended, colour written, no depth write, stencil reference 2.
		bool reticle_draw(ID3D11DeviceContext* c, UINT count)
		{
			if (!in_eye_render || scope_rendering || count != reticle_indices)
			{
				return false;
			}
			ComPtr<ID3D11DepthStencilState> state;
			UINT reference = 0;
			c->OMGetDepthStencilState(&state, &reference);
			if (!state || reference != reticle_stencil)
			{
				return false;
			}
			D3D11_DEPTH_STENCIL_DESC desc{};
			state->GetDesc(&desc);
			ComPtr<ID3D11BlendState> blend;
			float factor[4]{};
			UINT sample_mask = 0;
			c->OMGetBlendState(&blend, factor, &sample_mask);
			if (!desc.StencilEnable || desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO || !blend)
			{
				return false;
			}
			D3D11_BLEND_DESC blending{};
			blend->GetDesc(&blending);
			// #93: only the lens blend, ONE / INV_SRC_ALPHA, which every optic's own reticle quad uses (#137 S1). Every gun
			// also draws two additive (ONE / ONE) 6-index quads with stencil ref 2, iron sights included: drawn with the
			// lens shader they showed a red square on the sight while aiming.
			const D3D11_RENDER_TARGET_BLEND_DESC& target = blending.RenderTarget[0];
			return target.BlendEnable && target.RenderTargetWriteMask != 0 && target.SrcBlend == D3D11_BLEND_ONE && target.DestBlend == D3D11_BLEND_INV_SRC_ALPHA;
		}

		// The quad drawn with its own copy of the per-view block (VS and PS slot 2) in which the inverse
		// screen size (+0x18, +0x1C) puts the picture's anchor, 0.5 / inverse, on the sight line.
		constexpr UINT per_view_slot = 2;
		constexpr UINT per_view_bytes = 512;
		constexpr UINT inverse_size_offset = 0x18;
		ComPtr<ID3D11Buffer> reticle_block;  // the copy
		ComPtr<ID3D11Buffer> reticle_values; // the two floats, as a copy source

		bool draw_reticle_anchored(ID3D11DeviceContext* c, UINT count, UINT start, INT base, float tx, float ty)
		{
			ComPtr<ID3D11DeviceContext1> c1;
			D3D11_VIEWPORT viewport{};
			UINT viewports = 1;
			c->RSGetViewports(&viewports, &viewport);
			if (FAILED(c->QueryInterface(IID_PPV_ARGS(&c1))) || viewports != 1 || viewport.Width < 16.0f || viewport.Height < 16.0f
				|| !original_vs_set_constant_buffers1 || !original_ps_set_constant_buffers1)
			{
				return false;
			}
			ComPtr<ID3D11Buffer> vs_buffer, ps_buffer;
			UINT vs_first = 0, vs_count = 0, ps_first = 0, ps_count = 0;
			c1->VSGetConstantBuffers1(per_view_slot, 1, &vs_buffer, &vs_first, &vs_count);
			c1->PSGetConstantBuffers1(per_view_slot, 1, &ps_buffer, &ps_first, &ps_count);
			if (!ps_buffer || ps_count * 16 < per_view_bytes)
			{
				return false;
			}
			D3D11_BUFFER_DESC source{};
			ps_buffer->GetDesc(&source);
			if (ps_first * 16 + per_view_bytes > source.ByteWidth)
			{
				return false;
			}
			if (!reticle_block || !reticle_values)
			{
				ComPtr<ID3D11Device> device;
				c->GetDevice(&device);
				D3D11_BUFFER_DESC desc{};
				desc.ByteWidth = per_view_bytes;
				desc.Usage = D3D11_USAGE_DEFAULT;
				desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
				D3D11_BUFFER_DESC values = desc;
				values.ByteWidth = 16;
				values.BindFlags = D3D11_BIND_VERTEX_BUFFER;
				if (FAILED(device->CreateBuffer(&desc, nullptr, &reticle_block)) || FAILED(device->CreateBuffer(&values, nullptr, &reticle_values)))
				{
					reticle_block.Reset();
					reticle_values.Reset();
					return false;
				}
			}
			// The anchor moves by the sight line's place on screen: x right, y down.
			const float dx = tx * projection_sx * 0.5f * viewport.Width;
			const float dy = -ty * projection_sy * 0.5f * viewport.Height;
			const float inverse[4]{ 1.0f / std::fmax(viewport.Width + 2.0f * dx, 16.0f), 1.0f / std::fmax(viewport.Height + 2.0f * dy, 16.0f), 0.0f, 0.0f };
			c->UpdateSubresource(reticle_values.Get(), 0, nullptr, inverse, 0, 0);
			const UINT from = ps_first * 16;
			const D3D11_BOX head{ from, 0, 0, from + inverse_size_offset, 1, 1 };
			const D3D11_BOX two{ 0, 0, 0, 8, 1, 1 };
			const D3D11_BOX tail{ from + inverse_size_offset + 8, 0, 0, from + per_view_bytes, 1, 1 };
			c->CopySubresourceRegion(reticle_block.Get(), 0, 0, 0, 0, ps_buffer.Get(), 0, &head);
			c->CopySubresourceRegion(reticle_block.Get(), 0, inverse_size_offset, 0, 0, reticle_values.Get(), 0, &two);
			c->CopySubresourceRegion(reticle_block.Get(), 0, inverse_size_offset + 8, 0, 0, ps_buffer.Get(), 0, &tail);
			ID3D11Buffer* own = reticle_block.Get();
			const UINT zero = 0, whole = per_view_bytes / 16;
			const bool same = vs_buffer.Get() == ps_buffer.Get() && vs_first == ps_first;
			original_ps_set_constant_buffers1(c, per_view_slot, 1, &own, &zero, &whole);
			if (same)
			{
				original_vs_set_constant_buffers1(c, per_view_slot, 1, &own, &zero, &whole);
			}
			original_draw_indexed(c, count, start, base);
			ID3D11Buffer* ps_back = ps_buffer.Get();
			original_ps_set_constant_buffers1(c, per_view_slot, 1, &ps_back, &ps_first, &ps_count);
			if (same)
			{
				ID3D11Buffer* vs_back = vs_buffer.Get();
				original_vs_set_constant_buffers1(c, per_view_slot, 1, &vs_back, &vs_first, &vs_count);
			}
			return true;
		}

		std::mutex lens_eye_lock;
		pose lens_eye;            // the first eye as this frame renders it (camera_hook), OpenXR LOCAL
		bool lens_eye_valid{};
		std::atomic<std::uint64_t> lens_draws{};
		std::atomic<std::uint64_t> lens_skipped{};
		std::mutex lens_axes_lock;
		bool lens_axes_valid{};
		float lens_along[3]{}, lens_up[3]{}; // view space of the rendered eyes (both share the orientation)
		std::atomic<std::uint64_t> glass_masks{};
		std::atomic<std::uint64_t> glass_composed{};
		std::atomic<std::uint64_t> glass_no_picture{};
		std::atomic<float> glass_power_seen{};
		std::atomic<float> glass_scale_seen{};
		std::atomic<float> glass_line_uv[2]{}; // where the sight line falls in the scope picture (0.5, 0.5: its centre)
		std::atomic<int> glass_debug{}; // research (pipe glassdebug 1): the mask's quads in colour; 2: the reticle alone
		std::atomic<int> glass_quads_seen{};
		int glass_quads{};    // render thread: lens quads drawn into the mask in this eye render
		// Which lens draws are the glass (lens_math::choose_glass): every lens draw shows only where no first-person
		// geometry is (stencil test against 0x20), so its shape is not the glass; the ones the sight line passes
		// through are. Each draw's pixels, and its pixels at the line's point, are counted by occlusion queries, per eye
		// render (glass_eye, set where each eye render starts); a count is read back when the same query is issued again
		// (the same draw of the same eye a frame later).
		constexpr int glass_max_quads = glass_max_draws;

		void note_exposure_draw(ID3D11DeviceContext* c)
		{
			if (exposure_probe::armed())
			{
				exposure_probe::after_draw(c, scope_rendering ? 2 : glass_eye);
			}
		}
		std::uint64_t glass_area[2][glass_max_quads]{};
		std::uint64_t glass_on_line[2][glass_max_quads]{};
		glass_choice glass_kept[2];
		glass_key glass_keys[2][glass_max_quads]{}; // O2: each lens draw's identity in the eye render, by its mask bit
		glass_memory glass_remembered;              // render thread: the optics' glass draws by identity (remember_glass)
		std::atomic<unsigned> glass_remembered_seen{};
		std::uint64_t open_glass_optic{}; // render thread, #145: the optic last seen with its own glass on the line
		int glass_on_line_run{};          // render thread: the sighting eye's renders in a row with its glass on the line
		std::atomic<std::uint64_t> open_glass_seen{}; // the report's copy
		std::atomic<float> glass_field_seen{};
		std::atomic<float> glass_place_seen[3]{}; // O2: the eye in the optic's frame at the last composed glass
		std::atomic<float> glass_reach_seen{};
		std::atomic<int> glass_exit_seen{}; // research: the source line of draw_lens_picture's last early return
		std::atomic<std::uint64_t> glass_dark{}; // glass composed dark, with no picture ready
		std::atomic<std::uint64_t> eyepiece_from_finder{}; // virtual eyepieces placed by the finder's measurement
		std::atomic<float> scope_eye_box_m{ glass_eye_box }; // setting scope_eye_box (#139, owner 2026-11-24)
		std::atomic<std::uint64_t> glass_fallbacks{};
		// O3 (setting eyepiece_glass): the optic's glass is a disc at its eyepiece (the finder's, else the catalog's), drawn into
		// the glass mask's green at the optic's first lens draw of each eye render with the game's depth buffer bound, so the
		// first-person gun, the hands and the rim in front of it cover it. Not the game's lens draws found anew every frame
		// (their shape is not the glass, and some optics barely draw them: the AUG magnifier in the Prologue).
		std::atomic<bool> eyepiece_glass_on{ true };
		bool eyepiece_disc_drawn[2]{};                   // render thread: drawn in this eye render's mask
		std::atomic<std::uint64_t> eyepiece_discs{};     // drawn into the mask
		std::atomic<std::uint64_t> eyepiece_disc_glass{}; // composed as the glass
		std::atomic<int> eyepiece_disc_source{};         // the last one's: 1 catalog, 2 finder
		std::atomic<int> eyepiece_disc_exit{};           // research: why the last one was not drawn (0 drawn)
		constexpr float eyepiece_disc_nearer = 0.003f;   // its depth this much toward the eye: the rim it sits on does not cover it
		std::atomic<ULONGLONG> glass_shown_at{};
		std::atomic<int> glass_pick_seen{ -1 };
		std::atomic<std::uint64_t> glass_area_seen[glass_max_quads]{};
		constexpr float glass_min_power = 1.25f;
		// The optic's glass shows its own picture: a magnifying power, or a 1x night-vision or thermal sight (#166).
		bool glass_power(float power)
		{
			return power >= glass_min_power || (power >= 1.0f && optic_vision_now() != 0);
		}
		// Owner 2026-11-24: the optic's own reticle in its glass. Each reticle quad of a magnifying optic drawn in an eye
		// render (the ACOG: its lines, then its chevron; a scope: one art) is kept with its texture and placement; the glass
		// samples them by the slope off the sight line, magnified with the world, in the art's own colours. Render thread.
		constexpr int glass_max_arts = 3;
		struct glass_art
		{
			ComPtr<ID3D11ShaderResourceView> view;
			float span{};      // the art's height as a slope through the glass
			float aspect{ 1.0f };
			float anchor[2]{ 0.5f, 0.5f };
		};
		glass_art glass_arts[2][glass_max_arts];
		int glass_art_count[2]{};
		std::atomic<int> glass_arts_seen{};
		std::atomic<float> glass_art_seen[glass_max_arts][4]{}; // size-free report: span, aspect, anchor

		// Research (pipe scope): the last reticle quads' material blocks (ps cb1, 20 floats) as read at their draw.
		std::mutex material_seen_lock;
		float material_seen[4][20]{};
		std::string material_context[4]; // the art's size, the pixel shader, every bound vs / ps block's first 16 floats
		unsigned material_seen_next{};

		void note_material_seen(ID3D11DeviceContext* c, ID3D11DeviceContext1* c1, const float (&block)[20])
		{
			std::string text;
			char line[160];
			ComPtr<ID3D11ShaderResourceView> view;
			c->PSGetShaderResources(3, 1, &view);
			if (view)
			{
				ComPtr<ID3D11Resource> resource;
				view->GetResource(&resource);
				ComPtr<ID3D11Texture2D> texture;
				if (resource && SUCCEEDED(resource.As(&texture)))
				{
					D3D11_TEXTURE2D_DESC desc{};
					texture->GetDesc(&desc);
					std::snprintf(line, sizeof(line), " t3=%ux%u", desc.Width, desc.Height);
					text += line;
				}
			}
			ComPtr<ID3D11PixelShader> shader;
			c->PSGetShader(&shader, nullptr, nullptr);
			std::snprintf(line, sizeof(line), " ps=%p", static_cast<void*>(shader.Get()));
			text += line;
			for (int stage = 0; stage < 2; ++stage)
			{
				for (UINT slot = 0; slot < 4; ++slot)
				{
					ComPtr<ID3D11Buffer> buffer;
					UINT first = 0, number = 0;
					if (stage == 0)
					{
						c1->VSGetConstantBuffers1(slot, 1, &buffer, &first, &number);
					}
					else
					{
						c1->PSGetConstantBuffers1(slot, 1, &buffer, &first, &number);
					}
					float values[32]{};
					if (!buffer || !read_arena_block(buffer.Get(), first, 8, values))
					{
						continue;
					}
					std::snprintf(line, sizeof(line), "\n    %s cb%u:", stage == 0 ? "vs" : "ps", slot);
					text += line;
					for (float value : values)
					{
						std::snprintf(line, sizeof(line), " %.4g", value);
						text += line;
					}
				}
			}
			const std::lock_guard guard(material_seen_lock);
			std::memcpy(material_seen[material_seen_next % 4], block, sizeof(block));
			material_context[material_seen_next % 4] = text;
			++material_seen_next;
		}

		bool copy_buffer_bytes(ID3D11DeviceContext* c, ID3D11Buffer* buffer, UINT offset, UINT bytes, std::vector<std::uint8_t>& out);

		// A scope reticle's quad (lens_math::scope_art_from_quad), read from its index and vertex buffers once per buffer
		// place (a read back stalls the GPU; a new gun or optic brings new places).
		struct scope_quad_entry
		{
			ID3D11Buffer* vertices{};
			ID3D11Buffer* indices{};
			UINT vertex_offset{}, index_offset{}, start{};
			INT base{};
			bool valid{};
			reticle_material art;
		};
		scope_quad_entry scope_quads[16];
		unsigned scope_quads_next{};
		std::atomic<std::uint64_t> scope_quad_reads{};
		std::atomic<std::uint64_t> scope_arts_noted{};

		bool scope_art_for_draw(ID3D11DeviceContext* c, UINT count, UINT start, INT base, reticle_material& art)
		{
			if (count != 6)
			{
				return false;
			}
			ComPtr<ID3D11Buffer> index_buffer;
			DXGI_FORMAT format{};
			UINT index_offset = 0;
			c->IAGetIndexBuffer(&index_buffer, &format, &index_offset);
			ComPtr<ID3D11Buffer> vertex_buffer;
			UINT stride = 0, vertex_offset = 0;
			c->IAGetVertexBuffers(0, 1, &vertex_buffer, &stride, &vertex_offset);
			if (!index_buffer || !vertex_buffer || stride < 28)
			{
				return false;
			}
			for (const scope_quad_entry& entry : scope_quads)
			{
				if (entry.vertices == vertex_buffer.Get() && entry.indices == index_buffer.Get() && entry.vertex_offset == vertex_offset && entry.index_offset == index_offset
					&& entry.start == start && entry.base == base)
				{
					art = entry.art;
					return entry.valid;
				}
			}
			scope_quad_entry& entry = scope_quads[scope_quads_next++ % 16];
			entry = {};
			entry.vertices = vertex_buffer.Get();
			entry.indices = index_buffer.Get();
			entry.vertex_offset = vertex_offset;
			entry.index_offset = index_offset;
			entry.start = start;
			entry.base = base;
			++scope_quad_reads;
			const UINT index_size = format == DXGI_FORMAT_R32_UINT ? 4 : 2;
			std::vector<std::uint8_t> index_bytes, vertex_bytes;
			if (!copy_buffer_bytes(c, index_buffer.Get(), index_offset + start * index_size, count * index_size, index_bytes))
			{
				return false;
			}
			UINT corners[4]{};
			int found = 0;
			for (UINT i = 0; i < count && found < 4; ++i)
			{
				UINT value = 0;
				std::memcpy(&value, index_bytes.data() + i * index_size, index_size);
				if (std::find(corners, corners + found, value) == corners + found)
				{
					corners[found++] = value;
				}
			}
			const UINT highest = *std::max_element(corners, corners + found);
			if (found != 4 || base < 0 || highest > 64
				|| !copy_buffer_bytes(c, vertex_buffer.Get(), vertex_offset + static_cast<UINT>(base) * stride, (highest + 1) * stride, vertex_bytes))
			{
				return false;
			}
			float position[4][2]{}, uv[4][2]{};
			for (int k = 0; k < 4; ++k)
			{
				std::uint16_t words[4]{}, uvs[2]{};
				std::memcpy(words, vertex_bytes.data() + corners[k] * stride, sizeof(words));
				std::memcpy(uvs, vertex_bytes.data() + corners[k] * stride + 24, sizeof(uvs));
				// A flat quad in its model (z 0, w 1).
				if (half_to_float(words[2]) != 0.0f || half_to_float(words[3]) != 1.0f)
				{
					return false;
				}
				position[k][0] = half_to_float(words[0]);
				position[k][1] = half_to_float(words[1]);
				uv[k][0] = half_to_float(uvs[0]);
				uv[k][1] = half_to_float(uvs[1]);
			}
			entry.valid = scope_art_from_quad(position, uv, entry.art);
			art = entry.art;
			return entry.valid;
		}

		void reset_glass_arts(int eye)
		{
			for (glass_art& slot : glass_arts[eye])
			{
				slot = {};
			}
			glass_art_count[eye] = 0;
		}

		void note_glass_art(ID3D11DeviceContext* c, const reticle_material& art, float span)
		{
			const int eye = glass_eye == 1 ? 1 : 0;
			if (glass_art_count[eye] >= glass_max_arts || span <= 0.0f)
			{
				return;
			}
			ComPtr<ID3D11ShaderResourceView> view;
			c->PSGetShaderResources(3, 1, &view);
			if (!view)
			{
				return;
			}
			glass_art& slot = glass_arts[eye][glass_art_count[eye]++];
			slot.view = view;
			slot.span = span;
			slot.aspect = art.aspect;
			slot.anchor[0] = art.anchor[0];
			slot.anchor[1] = art.anchor[1];
		}

		// Rifle scopes (the catalog's zoom_card): the zoom model is a black card with a hole, so the hip model (the real
		// scope) is drawn and the reticle quad, a part of the zoom model, never comes. Its art is read once per gun and
		// optic: the eye render's stencilled draws of the hip model are learned in one render, the zoom model is forced
		// (weapon/zoom_mesh) and every stencilled draw not learned (the card, the zoom model's parts) is hidden until the
		// reticle quad has been read and the hip model is back. The texture is kept alive by its view. Render thread.
		std::atomic<bool> reticle_capture_on{ true };
		struct cached_scope_art
		{
			std::uint64_t kit{};
			ComPtr<ID3D11ShaderResourceView> view;
			reticle_material art;
		};
		constexpr int scope_art_cache_size = 8;
		cached_scope_art scope_art_cache[scope_art_cache_size];
		unsigned scope_art_cache_next{};
		std::uint64_t capture_failed[scope_art_cache_size]{};
		unsigned capture_failed_next{};
		enum class capture_step
		{
			idle,
			learn,    // these eye-0 renders: note the hip model's stencilled draws
			forcing,  // the zoom model is wanted: unlearned stencilled draws hidden, the reticle quad read
			settling, // released: still hiding while the hip model comes back
		};
		capture_step capture{};
		std::uint64_t capture_kit{};
		int capture_renders{};
		bool capture_learning{}; // this render
		bool capture_hiding{};   // this render
		std::vector<std::uint64_t> capture_learned;
		ID3D11DepthStencilState* capture_state_seen{};
		UINT capture_reference_seen{};
		bool capture_state_stencilled{};
		std::atomic<int> capture_step_seen{};
		std::atomic<std::uint64_t> captures_done{};
		std::atomic<std::uint64_t> captures_failed{};
		std::atomic<std::uint64_t> capture_hidden{};
		std::atomic<std::uint64_t> capture_quads{};
		std::atomic<std::uint64_t> cached_arts_used{};
		std::atomic<bool> capture_held{};  // research (pipe scopecapture hold 1)
		std::atomic<bool> capture_clear{}; // pipe scopecapture clear: done at the next eye-0 render
		constexpr int capture_force_renders = 60;  // eye-0 renders the zoom model is waited for before the kit counts as failed
		constexpr int capture_settle_renders = 12; // eye-0 renders still hidden after the release (the game's factor lags)
		constexpr int capture_steady_renders = 60; // eye-0 renders the kit stands before its draws are learned (the gun is drawn)
		constexpr int capture_learn_renders = 3;   // eye-0 renders whose stencilled draws are the hip model's

		const cached_scope_art* cached_art_for(std::uint64_t kit)
		{
			for (const cached_scope_art& entry : scope_art_cache)
			{
				if (kit && entry.kit == kit && entry.view)
				{
					return &entry;
				}
			}
			return nullptr;
		}

		bool capture_has_failed(std::uint64_t kit)
		{
			return std::find(std::begin(capture_failed), std::end(capture_failed), kit) != std::end(capture_failed);
		}

		// The first-person gun and arms (stencil 32 replaced) and the lens draws (stencil 2): the draws a zoom model has.
		bool stencilled_draw(ID3D11DeviceContext* c)
		{
			ComPtr<ID3D11DepthStencilState> state;
			UINT reference = 0;
			c->OMGetDepthStencilState(&state, &reference);
			if (!state)
			{
				return false;
			}
			if (state.Get() != capture_state_seen || reference != capture_reference_seen)
			{
				D3D11_DEPTH_STENCIL_DESC d{};
				state->GetDesc(&d);
				capture_state_seen = state.Get();
				capture_reference_seen = reference;
				capture_state_stencilled = d.StencilEnable
					&& ((reference == 32 && (d.StencilWriteMask & 0x20) != 0 && d.FrontFace.StencilFunc == D3D11_COMPARISON_ALWAYS
							&& d.FrontFace.StencilPassOp == D3D11_STENCIL_OP_REPLACE)
						|| reference == reticle_stencil);
			}
			return capture_state_stencilled;
		}

		std::uint64_t capture_draw_key(ID3D11DeviceContext* c, UINT count, UINT start, INT base)
		{
			ComPtr<ID3D11PixelShader> shader;
			c->PSGetShader(&shader, nullptr, nullptr);
			std::uint64_t key = reinterpret_cast<std::uintptr_t>(shader.Get());
			key = (key ^ count) * 1099511628211ull;
			key = (key ^ start) * 1099511628211ull;
			key = (key ^ static_cast<std::uint32_t>(base)) * 1099511628211ull;
			return key;
		}

		void finish_capture(bool done)
		{
			weapon::set_zoom_mesh_capture(false);
			if (!done && capture_kit)
			{
				capture_failed[capture_failed_next++ % scope_art_cache_size] = capture_kit;
				++captures_failed;
				log::write("eye pass: scope reticle not captured (%016llx)", static_cast<unsigned long long>(capture_kit));
			}
			capture = capture_step::settling;
			capture_renders = 0;
		}

		// Each eye render's start.
		void reticle_capture_begin_eye(int eye)
		{
			if (eye == 0)
			{
				if (capture_clear.exchange(false))
				{
					for (cached_scope_art& entry : scope_art_cache)
					{
						entry = {};
					}
					std::fill(std::begin(capture_failed), std::end(capture_failed), 0);
				}
				const std::uint64_t kit = gun_kit_now();
				const bool wanted = reticle_capture_on.load(std::memory_order_relaxed)
					&& !safety::mod_disabled() && kit && optic_zoom_card_now() && glass_power(optic_power_now()) && !cached_art_for(kit)
					&& !capture_has_failed(kit);
				switch (capture)
				{
				case capture_step::idle:
					// The kit is published as the gun is given, before it is drawn: learned then, the whole new gun would
					// count as zoom model and vanish during the capture. So the kit must stand a while first.
					if (!wanted || kit != capture_kit)
					{
						capture_kit = wanted ? kit : 0;
						capture_renders = 0;
					}
					else if (++capture_renders >= capture_steady_renders)
					{
						capture = capture_step::learn;
						capture_learned.clear();
						capture_renders = 0;
					}
					break;
				case capture_step::learn:
					if (kit != capture_kit)
					{
						capture = capture_step::idle;
						capture_kit = 0;
					}
					else if (++capture_renders >= capture_learn_renders)
					{
						std::sort(capture_learned.begin(), capture_learned.end());
						capture_learned.erase(std::unique(capture_learned.begin(), capture_learned.end()), capture_learned.end());
						capture = capture_step::forcing;
						capture_renders = 0;
						weapon::set_zoom_mesh_capture(true);
						log::write("eye pass: scope reticle capture (%016llx): %zu hip draws learned, zoom model forced", static_cast<unsigned long long>(capture_kit),
							capture_learned.size());
					}
					break;
				case capture_step::forcing:
					if (kit != capture_kit || !reticle_capture_on.load(std::memory_order_relaxed))
					{
						capture_kit = 0; // another gun now: no failure of this one
						finish_capture(false);
					}
					else if (cached_art_for(capture_kit) && !capture_held.load(std::memory_order_relaxed))
					{
						finish_capture(true); // a research hold let go
					}
					else if (++capture_renders > capture_force_renders && !capture_held.load(std::memory_order_relaxed))
					{
						finish_capture(false);
					}
					break;
				case capture_step::settling:
					if (++capture_renders > capture_settle_renders)
					{
						log::write("eye pass: scope reticle capture: done, %llu draws hidden in all", static_cast<unsigned long long>(capture_hidden.load()));
						capture = capture_step::idle;
					}
					break;
				}
				capture_step_seen = static_cast<int>(capture);
			}
			capture_learning = eye == 0 && capture == capture_step::learn;
			capture_hiding = capture == capture_step::forcing || capture == capture_step::settling;
		}

		// Draw-time, in an eye render: true when the draw is to be left out (a zoom model part while capturing).
		bool reticle_capture_draw(ID3D11DeviceContext* c, UINT count, UINT start, INT base)
		{
			if ((!capture_learning && !capture_hiding) || !in_eye_render || scope_rendering || !stencilled_draw(c))
			{
				return false;
			}
			const std::uint64_t key = capture_draw_key(c, count, start, base);
			if (capture_learning)
			{
				if (capture_learned.size() < 4096)
				{
					capture_learned.push_back(key);
				}
				return false;
			}
			if (std::binary_search(capture_learned.begin(), capture_learned.end(), key))
			{
				return false;
			}
			if (capture == capture_step::forcing && count == reticle_indices && !cached_art_for(capture_kit))
			{
				reticle_material art;
				ComPtr<ID3D11ShaderResourceView> view;
				c->PSGetShaderResources(3, 1, &view);
				if (scope_art_for_draw(c, count, start, base, art) && view)
				{
					++capture_quads;
					cached_scope_art& entry = scope_art_cache[scope_art_cache_next++ % scope_art_cache_size];
					entry.kit = capture_kit;
					entry.view = view;
					entry.art = art;
					++captures_done;
					log::write("eye pass: scope reticle captured (%016llx): aspect %.3f anchor (%.3f %.3f)", static_cast<unsigned long long>(capture_kit), art.aspect,
						art.anchor[0], art.anchor[1]);
					if (!capture_held.load(std::memory_order_relaxed))
					{
						finish_capture(true);
					}
				}
			}
			++capture_hidden;
			return true;
		}

		// Compose time: a rifle scope's glass with no art drawn this render takes its captured one.
		void cached_glass_art(int eye)
		{
			if (glass_art_count[eye] != 0 || !optic_zoom_card_now())
			{
				return;
			}
			const cached_scope_art* entry = cached_art_for(gun_kit_now());
			const float power = optic_power_now();
			if (!entry || !glass_power(power))
			{
				return;
			}
			const float level_fov = optic_level_fov_now();
			glass_art& slot = glass_arts[eye][glass_art_count[eye]++];
			slot.view = entry->view;
			slot.span = glass_reticle_span(scope_art_span(entry->art.aspect, level_fov > 0.5f ? level_fov : 10.0f), power);
			slot.aspect = entry->art.aspect;
			slot.anchor[0] = entry->art.anchor[0];
			slot.anchor[1] = entry->art.anchor[1];
			++cached_arts_used;
		}
		struct lens_reticle_resources
		{
			ComPtr<ID3D11Device> device;
			ComPtr<ID3D11PixelShader> ps;
			ComPtr<ID3D11PixelShader> mask_ps;
			ComPtr<ID3D11Buffer> constants;
			ComPtr<ID3D11SamplerState> sampler;
			ComPtr<ID3D11BlendState> mask_blend;
			ComPtr<ID3D11Texture2D> mask;         // #139: which lens quads cover each pixel (r, bit k = quad k), the reticle (a)
			ComPtr<ID3D11Query> area[2][glass_max_quads];
			bool area_issued[2][glass_max_quads]{};
			ComPtr<ID3D11Query> on_line[2][glass_max_quads]; // the quad's pixels at the sight line's point
			bool on_line_issued[2][glass_max_quads]{};
			ComPtr<ID3D11PixelShader> probe_ps;
			ComPtr<ID3D11BlendState> probe_blend;
			ComPtr<ID3D11RenderTargetView> mask_target;
			ComPtr<ID3D11ShaderResourceView> mask_view;
			// O3: the eyepiece disc (eyepiece_disc_shader).
			ComPtr<ID3D11VertexShader> disc_vs;
			ComPtr<ID3D11PixelShader> disc_ps;
			ComPtr<ID3D11Buffer> disc_constants;
			ComPtr<ID3D11BlendState> disc_blend;
			ComPtr<ID3D11DepthStencilState> disc_depth;
			ComPtr<ID3D11RasterizerState> disc_raster;
			bool disc_failed{};
			bool failed{};
		} lens_reticle;
		// Research (pipe lensfix <dx eye 1> <dx eye 2>): metres added to each eye's view x; and what the last
		// draw of each eye used, for the report.
		std::atomic<float> lens_extra_dx[2]{};
		std::mutex lens_debug_lock;
		float lens_debug_eye[2][3]{};
		float lens_debug_centre[2][4]{}; // the lens centre in view space, and its ndc x
		float lens_debug_quad[3]{};
		const char lens_shader[] = R"(
cbuffer corners : register(b0)
{
	float4 clip[4];
	// #139 scope_glass, ps_glass only:
	float4 view;   // the eye's image: x, y, width, height
	float4 proj;   // x scale, y scale, mask pixels per image pixel (x, y)
	float4 right;  // the gun's right, up and sight line in this eye's view space; right.w: the power
	float4 up;
	float4 along;  // w: the field stop (slope off the line), closing as the eye leaves the line
	float4 glass;  // picture uv per world tangent, the lens quads that are the glass (bits), 1 = dark (not the sighting eye)
	float4 colour; // the reticle's light marks
	float4 arts[3]; // the optic's own reticle arts: their point on the line (uv), height span (slope), aspect
	float4 art_count;  // x: arts; yzw: the picture's right (#158)
	float4 picture_up; // xyz: the picture's up, in this eye's view space
	// O2 (stereo/optic_model, same numbers): the eye in the optic's frame, off the line along the gun's right and up (xy),
	// back from the eye point (z), the exit pupil's radius (w); its soft edge (x) and the field stop as a slope (y).
	float4 model;
	float4 model_edge;
	float4 eyepiece; // the virtual eyepiece: its centre in this eye's view (xyz), radius (w), metres; square to the line
};
// model_edge.z: 1 = a solid glass (dark where no light comes through), 0 = see-through there (alpha = light).
// optic_model::light: light through the exit pupil and the field stop along the ray at this slope off the line.
float optic_light(float2 slope)
{
	float through = 1.0 - smoothstep(model.w - model_edge.x, model.w + model_edge.x, length(model.xy + slope * model.z));
	return through * (1.0 - smoothstep(0.85 * model_edge.y, model_edge.y, length(slope)));
}
Texture2D picture : register(t0);
Texture2D mask : register(t1);
Texture2D art0 : register(t2);
Texture2D art1 : register(t3);
Texture2D art2 : register(t4);
SamplerState linear_clamp : register(s0);
float4 art_mark(Texture2D art, float4 place, float2 slope)
{
	float2 uv = place.xy + float2(slope.x / (place.z * place.w), -slope.y / place.z);
	return all(uv >= 0.0) && all(uv <= 1.0) ? art.SampleLevel(linear_clamp, uv, 0) : float4(0.0, 0.0, 0.0, 0.0);
}
// Over the seen picture in the art's own colours: dark lines dark, light marks (white art) in the sight's colour.
float3 over_art(float3 seen, float4 a)
{
	return seen * (1.0 - a.a) + a.rgb * colour.rgb * a.a;
}
struct v2p { float4 position : SV_Position; float2 uv : TEXCOORD0; };
v2p vs(uint id : SV_VertexID)
{
	v2p o;
	o.position = clip[id];
	o.uv = float2(id & 1, id >> 1);
	return o;
}
float4 ps(v2p i) : SV_Target { return picture.Sample(linear_clamp, i.uv); }
v2p vs_full(uint id : SV_VertexID)
{
	v2p o;
	o.uv = float2((id << 1) & 2, id & 2);
	o.position = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
	return o;
}
// Inside the optic's glass (every lens quad of this eye render covers it): Great Destroyer's lens, what is seen at a
// slope off the sight line is the world at slope / power, read from the scope picture (centred on the sight line);
// past the picture's disc black, the tube; the reticle over it.
float4 ps_glass(v2p i) : SV_Target
{
	float4 m = mask.Load(int3(i.position.xy * proj.zw, 0));
	uint quads = (uint)round(m.r * 255.0);
	float2 ndc = float2((i.position.x - view.x) / view.z * 2.0 - 1.0, 1.0 - (i.position.y - view.y) / view.w * 2.0);
	if (glass.w > 1.5) // research (pipe glassdebug 2): the glass black, the reticle art in it pure green (its drawn size)
	{
		bool in_glass = glass.y < -1.5 ? m.g > 0.5 : (quads & (glass.y < -0.5 ? 0xffu : (uint)glass.y)) != 0;
		if (!in_glass)
			discard;
		return float4(0.0, m.a, 0.0, 1.0);
	}
	if (glass.w > 0.5) // research (pipe glassdebug): quad 0 red, 1 green, 2 blue; the sight line's point magenta
	{
		float2 line_at = float2(along.x / -along.z * proj.x, along.y / -along.z * proj.y);
		if (along.z < 0.0 && length((ndc - line_at) * view.zw * 0.5) < 10.0)
			return float4(1.0, 0.0, 1.0, 1.0); // magenta
		if (quads == 0)
			discard;
		return float4(quads & 1, (quads >> 1) & 1, (quads >> 2) & 1, 1.0) * 0.6;
	}
	// glass.y >= 0: the lens draws (bits) that are the glass; -1: a virtual eyepiece, the disc `eyepiece` square to the
	// sight line, for an optic with no lens draw (the SRS's hip model); -2 (O3): the eyepiece disc drawn into the mask's
	// green with the eye render's depth (draw_eyepiece_disc), so what is in front of it covers it.
	bool disc = glass.y < -1.5;
	bool virtual_eyepiece = !disc && glass.y < -0.5;
	if (disc ? m.g < 0.5 : !virtual_eyepiece && (quads & (uint)glass.y) == 0)
		discard;
	bool see_through = (disc || virtual_eyepiece) && model_edge.z < 0.5;
	float3 ray = float3(ndc.x / proj.x, ndc.y / proj.y, -1.0);
	float ahead = dot(ray, along.xyz);
	if (virtual_eyepiece && (ahead <= 0.0 || length(ray * (dot(eyepiece.xyz, along.xyz) / ahead) - eyepiece.xyz) > eyepiece.w))
		discard;
	float3 seen = float3(0.0, 0.0, 0.0);
	// O2: a glass with no light through it (or no picture yet) is dark; a virtual eyepiece is no real glass, so where no
	// light comes through it shows what is behind it (alpha = light).
	if (ahead > 0.0 && glass.z < 0.5)
	{
		float2 slope = float2(dot(ray, right.xyz), dot(ray, up.xyz)) / ahead;
		float lit = optic_light(slope);
		if ((disc || virtual_eyepiece) && art_count.x < 0.5 && m.a <= 0.0 && length(slope) < 0.0035) // an aim point when no reticle art was seen
			return float4(colour.rgb * lit, see_through ? lit : 1.0);
		// The world at slope / power off the line (right.w: the power), found in the picture, which is rendered along
		// the scope camera, the gun's line (#158: its axes in this eye's view; glass.x: uv per world tangent).
		float3 way = along.xyz + (right.xyz * slope.x + up.xyz * slope.y) / right.w;
		float3 picture_right = art_count.yzw;
		float3 picture_ahead = cross(picture_up.xyz, picture_right);
		float forward = dot(way, picture_ahead);
		if (forward > 0.0)
		{
			float2 uv = 0.5 + float2(dot(way, picture_right), -dot(way, picture_up.xyz)) / forward * glass.x;
			if (length(uv - 0.5) <= 0.5)
				seen = picture.SampleLevel(linear_clamp, uv, 0).rgb;
		}
		float alpha = see_through ? lit : 1.0;
		if (art_count.x > 0.5)
		{
			// The optic's own reticle (the focal plane: magnified with the world, dark with it where no light comes through).
			seen = over_art(seen, art_mark(art0, arts[0], slope));
			if (art_count.x > 1.5)
				seen = over_art(seen, art_mark(art1, arts[1], slope));
			if (art_count.x > 2.5)
				seen = over_art(seen, art_mark(art2, arts[2], slope));
			return float4(seen * lit, alpha);
		}
		seen *= lit;
		return float4(seen * (1.0 - m.a) + colour.rgb * m.a * lit, alpha);
	}
	if (see_through)
		discard;
	return float4(seen, 1.0);
}
)";
		struct lens_resources
		{
			ComPtr<ID3D11Device> device;
			ComPtr<ID3D11VertexShader> vs;
			ComPtr<ID3D11PixelShader> ps;
			ComPtr<ID3D11VertexShader> glass_vs; // #139
			ComPtr<ID3D11PixelShader> glass_ps;
			ComPtr<ID3D11Buffer> corners;
			ComPtr<ID3D11SamplerState> sampler;
			ComPtr<ID3D11BlendState> blend;
			ComPtr<ID3D11RasterizerState> raster;
			ID3D11Resource* target{};
			ComPtr<ID3D11RenderTargetView> target_view;
			ID3D11Texture2D* texture{};
			ComPtr<ID3D11ShaderResourceView> view;
			bool failed{};
		} lens;

		bool lens_pipeline(ID3D11DeviceContext* c)
		{
			ComPtr<ID3D11Device> device;
			c->GetDevice(&device);
			if (lens.failed || !device)
			{
				return false;
			}
			if (lens.device.Get() == device.Get() && lens.ps)
			{
				return true;
			}
			lens = {};
			lens.device = device;
			ComPtr<ID3DBlob> vs, ps, glass_vs, glass_ps, messages;
			if (FAILED(D3DCompile(lens_shader, sizeof(lens_shader) - 1, "lens", nullptr, nullptr, "vs", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vs, &messages))
				|| FAILED(D3DCompile(lens_shader, sizeof(lens_shader) - 1, "lens", nullptr, nullptr, "ps", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &ps, &messages))
				|| FAILED(D3DCompile(lens_shader, sizeof(lens_shader) - 1, "lens", nullptr, nullptr, "vs_full", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &glass_vs, &messages))
				|| FAILED(D3DCompile(lens_shader, sizeof(lens_shader) - 1, "lens", nullptr, nullptr, "ps_glass", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &glass_ps, &messages)))
			{
				log::write("eye pass: lens shader failed: %s", messages ? static_cast<const char*>(messages->GetBufferPointer()) : "");
				lens.failed = true;
				return false;
			}
			D3D11_BUFFER_DESC buffer{};
			buffer.ByteWidth = 16 * 32; // VSSetConstantBuffers1 binds whole multiples of 16 constants; ps_glass reads 32
			buffer.Usage = D3D11_USAGE_DEFAULT;
			buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			D3D11_SAMPLER_DESC sampler{};
			sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
			sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
			sampler.MaxLOD = D3D11_FLOAT32_MAX;
			D3D11_BLEND_DESC blend{};
			blend.RenderTarget[0].BlendEnable = TRUE; // the picture is premultiplied (scope_compose)
			blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
			blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
			blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
			blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
			blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
			blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
			blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
			D3D11_RASTERIZER_DESC raster{};
			raster.FillMode = D3D11_FILL_SOLID;
			raster.CullMode = D3D11_CULL_NONE;
			raster.DepthClipEnable = FALSE;
			if (FAILED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &lens.vs))
				|| FAILED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &lens.ps))
				|| FAILED(device->CreateVertexShader(glass_vs->GetBufferPointer(), glass_vs->GetBufferSize(), nullptr, &lens.glass_vs))
				|| FAILED(device->CreatePixelShader(glass_ps->GetBufferPointer(), glass_ps->GetBufferSize(), nullptr, &lens.glass_ps))
				|| FAILED(device->CreateBuffer(&buffer, nullptr, &lens.corners)) || FAILED(device->CreateSamplerState(&sampler, &lens.sampler))
				|| FAILED(device->CreateBlendState(&blend, &lens.blend)) || FAILED(device->CreateRasterizerState(&raster, &lens.raster)))
			{
				log::write("eye pass: lens pipeline failed");
				lens.failed = true;
				return false;
			}
			return true;
		}

		// v = conjugate(q) * (p - origin): a LOCAL point in the axes of a view at origin with orientation q.
		void to_view(const pose& eye, const float (&p)[3], float (&v)[3])
		{
			const float d[3]{ p[0] - eye.position[0], p[1] - eye.position[1], p[2] - eye.position[2] };
			const float* q = eye.orientation;
			const float ux = -q[0], uy = -q[1], uz = -q[2], w = q[3];
			const float cx = uy * d[2] - uz * d[1], cy = uz * d[0] - ux * d[2], cz = ux * d[1] - uy * d[0];
			v[0] = d[0] + 2.0f * (w * cx + uy * cz - uz * cy);
			v[1] = d[1] + 2.0f * (w * cy + uz * cx - ux * cz);
			v[2] = d[2] + 2.0f * (w * cz + ux * cy - uy * cx);
		}

		void rotate_by(const float (&q)[4], const float (&v)[3], float (&out)[3])
		{
			const float cx = q[1] * v[2] - q[2] * v[1], cy = q[2] * v[0] - q[0] * v[2], cz = q[0] * v[1] - q[1] * v[0];
			out[0] = v[0] + 2.0f * (q[3] * cx + q[1] * cz - q[2] * cy);
			out[1] = v[1] + 2.0f * (q[3] * cy + q[2] * cx - q[0] * cz);
			out[2] = v[2] + 2.0f * (q[3] * cz + q[0] * cy - q[1] * cx);
		}

		// O3: the held optic's eyepiece in this eye's view (along: the sight line there, a unit vector): its centre and radius,
		// square to the line. The finder's measurement of this gun's (2), else the catalog's (1), else the stand-in (0); -1
		// without the gun's eye point.
		// Owner 2026-12-14: the picture's disc moved and sized by hand for the sight in hand (Weapon > Sight picture), metres
		// along the gun's right, up and barrel; size times the radius. Read in the optic report to be put in the catalog.
		std::atomic<float> picture_tune_right{}, picture_tune_up{}, picture_tune_forward{}, picture_tune_size{ 1.0f };

		void tune_eyepiece(const pose& eye, const body::weapon_points& points, const float (&along)[3], float (&centre)[3], float& radius)
		{
			radius *= picture_tune_size.load(std::memory_order_relaxed);
			const float right_m = picture_tune_right.load(std::memory_order_relaxed), up_m = picture_tune_up.load(std::memory_order_relaxed),
				forward_m = picture_tune_forward.load(std::memory_order_relaxed);
			if (right_m == 0.0f && up_m == 0.0f && forward_m == 0.0f)
			{
				return;
			}
			// The gun's up (+y of Wep_Root) in this eye's view, square to the line; right = along x up.
			float up[3]{ 0.0f, 1.0f, 0.0f };
			if (points.has_root)
			{
				float world_up[3]{}, tip[3]{}, base[3]{};
				const float unit_y[3]{ 0.0f, 1.0f, 0.0f };
				rotate_by(points.root_rotation, unit_y, world_up);
				const float top[3]{ points.root[0] + world_up[0], points.root[1] + world_up[1], points.root[2] + world_up[2] };
				to_view(eye, top, tip);
				to_view(eye, points.root, base);
				for (int i = 0; i < 3; ++i)
				{
					up[i] = tip[i] - base[i];
				}
			}
			const float lean = up[0] * along[0] + up[1] * along[1] + up[2] * along[2];
			for (int i = 0; i < 3; ++i)
			{
				up[i] -= along[i] * lean;
			}
			const float length = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
			if (length < 1e-4f)
			{
				return;
			}
			for (float& v : up)
			{
				v /= length;
			}
			const float right[3]{ along[1] * up[2] - along[2] * up[1], along[2] * up[0] - along[0] * up[2], along[0] * up[1] - along[1] * up[0] };
			for (int i = 0; i < 3; ++i)
			{
				centre[i] += right[i] * right_m + up[i] * up_m + along[i] * forward_m;
			}
		}

		int eyepiece_in_view_found(const pose& eye, float eye_shift, const body::weapon_points& points, const float (&along)[3], float (&centre)[3], float& radius);

		// #185: the game's eye point (the sight line's point) in this eye's view space, as the eyepiece disc places it.
		std::atomic<float> reticle_window_override{}; // research (pipe reticlewindow <m> [ring step]): the opening's radius; -1 none
		std::atomic<float> reticle_window_rings{};
		// The opening the reticle is seen through: a scope's eyepiece (the catalog's or the gun's own), else the sight's window
		// at the optic bone (Wep_Scope1) with the catalog's radius. False: none known, the whole quad stays.
		bool reticle_window(int which, const float (&along)[3], float (&origin)[3], float& distance, float& radius)
		{
			const body::weapon_points points = body::latest_weapon_points();
			if (!points.has_sight)
			{
				return false;
			}
			pose eye;
			{
				const std::lock_guard guard(lens_eye_lock);
				if (!lens_eye_valid)
				{
					return false;
				}
				eye = lens_eye;
			}
			const int ring = which == 1 ? 1 : 0;
			const float eye_shift = (which == 1 ? block_shift() : 0.0f) - lens_extra_dx[ring].load(std::memory_order_relaxed);
			to_view(eye, points.sight_eye, origin);
			origin[0] -= eye_shift;
			const float override_radius = reticle_window_override.load(std::memory_order_relaxed);
			if (override_radius < 0.0f) // research: the whole quad, as before #185
			{
				return false;
			}
			float eyepiece_distance = 0.0f, eyepiece_radius = 0.0f;
			if (optic_eyepiece_now(eyepiece_distance, eyepiece_radius) && eyepiece_distance > 0.0f && eyepiece_radius > 0.0f)
			{
				distance = eyepiece_distance;
				radius = override_radius > 0.0f ? override_radius : eyepiece_radius;
				return true;
			}
			radius = override_radius > 0.0f ? override_radius : optic_window_now();
			if (radius <= 0.0f || !points.has_optic)
			{
				return false;
			}
			const float length = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
			if (length < 1e-4f)
			{
				return false;
			}
			float optic[3]{};
			to_view(eye, points.optic, optic);
			optic[0] -= eye_shift;
			distance = ((optic[0] - origin[0]) * along[0] + (optic[1] - origin[1]) * along[1] + (optic[2] - origin[2]) * along[2]) / length;
			return distance > 0.02f;
		}

		int eyepiece_in_view(const pose& eye, float eye_shift, const body::weapon_points& points, const float (&along)[3], float (&centre)[3], float& radius)
		{
			const int source = eyepiece_in_view_found(eye, eye_shift, points, along, centre, radius);
			if (source >= 0)
			{
				tune_eyepiece(eye, points, along, centre, radius);
			}
			return source;
		}

		int eyepiece_in_view_found(const pose& eye, float eye_shift, const body::weapon_points& points, const float (&along)[3], float (&centre)[3], float& radius)
		{
			float distance = 0.0f;
			const bool known = optic_eyepiece_now(distance, radius);
			if (!points.has_sight)
			{
				return -1;
			}
			float p[3]{};
			to_view(eye, points.sight_eye, p);
			p[0] -= eye_shift;
			for (int i = 0; i < 3; ++i)
			{
				centre[i] = p[i] + along[i] * distance;
			}
			float centre_gun[3]{}, measured_radius = 0.0f;
			if (points.has_root && eyepiece_measured(optic_key_now(), centre_gun, measured_radius))
			{
				float local[3]{};
				rotate_by(points.root_rotation, centre_gun, local);
				for (int i = 0; i < 3; ++i)
				{
					local[i] += points.root[i];
				}
				to_view(eye, local, centre);
				centre[0] -= eye_shift;
				radius = measured_radius;
				return 2;
			}
			return known ? 1 : 0;
		}

		// Render thread, right after an eye render (which: 0 first, 1 second), before its image is copied out: the
		// picture onto that image. True when it was drawn.
		bool draw_lens_picture(ID3D11DeviceContext* c, int which)
		{
			// #139: an optic's glass was marked in this eye render: the picture goes into it, not onto a flat quad; the
			// mask is cleared for the next eye render either way.
			const int quads = glass_quads;
			glass_quads = 0;
			const int ring = which == 1 ? 1 : 0;
			// O3: the eyepiece disc drawn into this eye render's mask (draw_eyepiece_disc).
			const bool disc = eyepiece_disc_drawn[ring];
			eyepiece_disc_drawn[ring] = false;
			const std::uint64_t* area = glass_area[ring];
			// The on-line queries are read back two eye renders late, so they are keyed by this render's draws as well (the same
			// draws come in the same order while the optic is held).
			const unsigned kept_bits = choose_glass(glass_kept[ring], area, glass_on_line[ring], quads);
			const scope_image planned = latest_scope_image();
			const bool learn = planned.texture && planned.eye == ring && GetTickCount64() - planned.at <= 200;
			const unsigned remembered = remember_glass(glass_remembered, optic_id_now(), glass_keys[ring], quads, glass_on_line_bits(area, glass_on_line[ring], quads), learn);
			glass_remembered_seen = remembered;
			const unsigned bits = kept_bits | remembered;
			const int pick = bits ? glass_kept[ring].smallest : -1;
			glass_pick_seen = pick;
			const bool masked = quads > 0 && (bits != 0 || glass_debug.load(std::memory_order_relaxed) == 1); // debug: every lens draw
			struct clear_mask
			{
				ID3D11DeviceContext* c;
				bool on;
				~clear_mask()
				{
					if (on && c && lens_reticle.mask_target)
					{
						const float zero[4]{};
						c->ClearRenderTargetView(lens_reticle.mask_target.Get(), zero);
					}
				}
			} clear_after{ c, quads > 0 };
			if (!c || !original_draw || projection_sx <= 0.0f || projection_sy <= 0.0f)
			{
				glass_exit_seen = 1741;
				return false;
			}
			const scope_image lens_image = latest_scope_image();
			// O2: the glass is marked whether or not a picture is ready (the picture is only rendered while light could
			// come through to the eye): without one it shows dark, as a real optic does from too far or beside it, instead
			// of the game's lens (the world at 1x through the tube) until the picture switched on.
			const bool fresh = lens_image.texture && GetTickCount64() - lens_image.at <= 200;
			// With the glass on, a magnified optic shows the picture only through the glass: its lens draws on the sight
			// line, else (its own glass closed, the SRS's hip model) a virtual eyepiece on the line; only to the eye behind
			// the sight (a real scope shows nothing to the eye beside it). Never the flat picture then.
			const bool glass_mode = glass_power(fresh ? lens_image.magnification : optic_power_now());
			const bool disc_glass = glass_mode && disc;
			if (!fresh && !(glass_mode && (masked || disc)))
			{
				glass_exit_seen = 1754;
				return false;
			}
			// #145 (headset 2026-11-24): the virtual eyepiece is only for an optic whose own glass is closed. A flip magnifier,
			// or an optic whose glass has been on the line since it was raised, has its own glass: with the eye a little off
			// the line it showed a second, flat disc 15 cm ahead of the eye in front of the real optic.
			const std::uint64_t optic = optic_id_now();
			const bool sighting = fresh && lens_image.eye == which;
			if (sighting)
			{
				// Fifteen eye renders in a row with a lens draw on the line: a lens draw crossing it for a moment as the gun
				// moves (the SRS's) is no open glass.
				glass_on_line_run = glass_mode && masked && bits != 0 ? glass_on_line_run + 1 : 0;
				if (glass_on_line_run >= 15)
				{
					open_glass_optic = optic;
					open_glass_seen = optic;
				}
			}
			// O2: a magnifier too (its glass not found in the Prologue, 2026-12-04): the disc sits at its catalog eyepiece and is
			// see-through where no light comes through, so it no longer stands in front of the real optic (#145).
			// A closed scope by the catalog (zoom_card) stays closed: with the eye a few cm behind the SRS 8x's aim point its
			// front-lens draws lie on the line for 15 renders, and the flag then switched its picture off for good (2026-12-14).
			const bool closed_eyepiece = optic != 0 && (optic != open_glass_optic || optic_zoom_card_now());
			const bool virtual_eyepiece = glass_mode && !masked && !disc && sighting && closed_eyepiece;
			const bool glass = (glass_mode && (masked || disc)) || virtual_eyepiece || (masked && glass_debug.load(std::memory_order_relaxed) == 1);
			if (virtual_eyepiece)
			{
				++glass_fallbacks;
			}
			if (!glass)
			{
				++lens_skipped;
				glass_exit_seen = 1782;
				return false;
			}
			pose eye;
			{
				const std::lock_guard guard(lens_eye_lock);
				if (!lens_eye_valid)
				{
					glass_exit_seen = 1789;
					return false;
				}
				eye = lens_eye;
			}
			// The lens's corners (the image top along the lens's up), in this eye's view; the second eye's camera is the
			// first one moved right by the eye shift.
			float right[3]{}, up[3]{};
			const float x_axis[3]{ 1.0f, 0.0f, 0.0f }, y_axis[3]{ 0.0f, 1.0f, 0.0f };
			const float(&q)[4] = lens_image.quad.orientation;
			rotate_by(q, x_axis, right);
			rotate_by(q, y_axis, up);
			const float half = 0.5f * lens_image.quad_size;
			const float sides[4][2]{ { -1.0f, 1.0f }, { 1.0f, 1.0f }, { -1.0f, -1.0f }, { 1.0f, -1.0f } };
			const float eye_shift = (which == 1 ? block_shift() : 0.0f) - lens_extra_dx[which].load(std::memory_order_relaxed);
			{
				float centre[3]{};
				to_view(eye, lens_image.quad.position, centre);
				centre[0] -= eye_shift;
				const std::lock_guard guard(lens_debug_lock);
				std::memcpy(lens_debug_eye[which], eye.position, sizeof(lens_debug_eye[which]));
				std::memcpy(lens_debug_centre[which], centre, sizeof(centre));
				lens_debug_centre[which][3] = centre[2] < -0.01f ? projection_sx * centre[0] / -centre[2] : 0.0f;
				std::memcpy(lens_debug_quad, lens_image.quad.position, sizeof(lens_debug_quad));
			}
			float clip[32][4]{}; // the 4 corners, padded to the 16 constants a binding takes; ps_glass reads all 32
			for (int k = 0; k < 4; ++k)
			{
				float corner[3]{}, v[3]{};
				for (int i = 0; i < 3; ++i)
				{
					corner[i] = lens_image.quad.position[i] + (sides[k][0] * right[i] + sides[k][1] * up[i]) * half;
				}
				to_view(eye, corner, v);
				v[0] -= eye_shift;
				if (v[2] > -0.01f && !glass) // the glass reads the picture by angle, not through this quad
				{
					++lens_skipped;
					glass_exit_seen = 1826;
					return false;
				}
				clip[k][0] = projection_sx * v[0];
				clip[k][1] = projection_sy * v[1];
				clip[k][2] = 0.5f * -v[2];
				clip[k][3] = -v[2];
			}
			if (!lens_pipeline(c))
			{
				glass_exit_seen = 1835;
				return false;
			}
			if (fresh && lens.texture != lens_image.texture)
			{
				lens.view.Reset();
				lens.texture = lens_image.texture;
				if (FAILED(lens.device->CreateShaderResourceView(lens_image.texture, nullptr, &lens.view)))
				{
					lens.texture = nullptr;
					glass_exit_seen = 1844;
					return false;
				}
			}
			// Onto the eye's finished image (tonemapped, as the scope picture is): the back buffer, whole.
			ID3D11Resource* const target = back_buffer.load();
			if (!target)
			{
				glass_exit_seen = 1851;
				return false;
			}
			if (lens.target != target)
			{
				lens.target_view.Reset();
				lens.target = target;
				if (FAILED(lens.device->CreateRenderTargetView(target, nullptr, &lens.target_view)))
				{
					lens.target = nullptr;
					glass_exit_seen = 1860;
					return false;
				}
			}
			ComPtr<ID3D11Texture2D> target_texture;
			D3D11_TEXTURE2D_DESC target_desc{};
			if (FAILED(target->QueryInterface(IID_PPV_ARGS(&target_texture))))
			{
				glass_exit_seen = 1867;
				return false;
			}
			target_texture->GetDesc(&target_desc);
			if (glass)
			{
				// The virtual eyepiece reads no mask: it can come before any lens draw made one (an ACOG given by `givegun`
				// crashed here on a null mask, 2026-12-10).
				D3D11_TEXTURE2D_DESC mask_desc{};
				mask_desc.Width = target_desc.Width;
				mask_desc.Height = target_desc.Height;
				if (lens_reticle.mask)
				{
					lens_reticle.mask->GetDesc(&mask_desc);
				}
				else if (!virtual_eyepiece)
				{
					glass_exit_seen = 2222;
					return false;
				}
				float along[3]{}, line_up[3]{}, r[3]{}, u[3]{};
				{
					const std::lock_guard guard(lens_axes_lock);
					std::memcpy(along, lens_along, sizeof(along));
					std::memcpy(line_up, lens_up, sizeof(line_up));
				}
				// The picture: rendered along this eye's axis, its disc lens_tan wide (glass_picture_uv).
				const float scale = fresh && lens_image.lens_tan > 1e-4f && lens_image.magnification >= 1.0f ? 0.5f / lens_image.lens_tan : 0.0f;
				if (!lens_axes(along, line_up, r, u) || (fresh && scale <= 0.0f))
				{
					glass_exit_seen = 1884;
					return false;
				}
				if (fresh)
				{
					const float zero[2]{};
					float line_uv[2]{};
					glass_picture_uv(along, r, u, zero, lens_image.magnification, lens_image.lens_tan, lens_image.picture, line_uv);
					glass_line_uv[0] = line_uv[0];
					glass_line_uv[1] = line_uv[1];
				}
				glass_scale_seen = scale;
				// O2 (stereo/optic_model): this eye in the optic's frame, from the game's eye point on the sight line; the optic's
				// field stop and exit pupil from its catalog record, the exit pupil no smaller than the VR eye box (setting
				// scope_eye_box). The shader lights each glass pixel by optic_model::light.
				optic_model::eye_place place{ 1.0f, 0.0f, 0.0f }; // without the gun's eye point: far off, dark
				// The virtual eyepiece (an optic without a lens draw in this render) is a disc square to the line at the optic's
				// eyepiece, in this eye's view: this gun's own once the finder has measured it (O1), else the catalog's.
				float eyepiece_radius = 0.0f;
				float eyepiece_centre[3]{ 0.0f, 0.0f, -1.0f };
				int eyepiece_source = -1;
				{
					const body::weapon_points points = body::latest_weapon_points();
					if (points.has_sight)
					{
						float p[3]{};
						to_view(eye, points.sight_eye, p);
						p[0] -= eye_shift;
						eyepiece_source = eyepiece_in_view(eye, eye_shift, points, along, eyepiece_centre, eyepiece_radius);
						// O4: the exit pupil the optic's eye relief behind its eyepiece (scope optic_pupil, the same rule).
						const float relief = optic_eye_relief_now();
						if (relief > 0.0f && eyepiece_source >= 1)
						{
							for (int i = 0; i < 3; ++i)
							{
								p[i] = eyepiece_centre[i] - along[i] * relief;
							}
						}
						place = optic_model::place(p, r, u, along);
						if (eyepiece_source == 2)
						{
							++eyepiece_from_finder;
						}
					}
				}
				if (disc_glass)
				{
					++eyepiece_disc_glass;
				}
				const optic_model::optic model{ fresh ? lens_image.magnification : optic_power_now(), optic_field_now(),
					(std::max)(optic_exit_pupil_now(), scope_eye_box_m.load(std::memory_order_relaxed)) };
				const float reach = optic_model::reach(model, place);
				const float zero_slope[2]{};
				const float field = optic_model::light(model, place, zero_slope); // the report's: light on the line
				glass_place_seen[0] = place.right;
				glass_place_seen[1] = place.up;
				glass_place_seen[2] = place.behind;
				glass_reach_seen = reach;
				glass_field_seen = field;
				if (virtual_eyepiece && reach <= 0.0f)
				{
					++lens_skipped; // the eye is not behind the closed scope's eyepiece: nothing to see through it
					glass_exit_seen = 1922;
					return false;
				}
				glass_field_seen = field;
				const float width = static_cast<float>(target_desc.Width), height = static_cast<float>(target_desc.Height);
				const int art_eye = which == 1 ? 1 : 0;
				cached_glass_art(art_eye);
				const int arts = glass_art_count[art_eye];
				glass_arts_seen = arts;
				// #158: the picture's axes in this eye's view (both eyes share the orientation).
				float picture_right[3]{}, picture_up[3]{};
				rotate_by(lens_image.picture, x_axis, picture_right);
				rotate_by(lens_image.picture, y_axis, picture_up);
				const float glass_constants[12][4]{
					{ 0.0f, 0.0f, width, height },
					{ projection_sx, projection_sy, static_cast<float>(mask_desc.Width) / width, static_cast<float>(mask_desc.Height) / height },
					{ r[0], r[1], r[2], model.power },
					{ u[0], u[1], u[2], 0.0f },
					{ along[0], along[1], along[2], model.field },
					{ scale, disc_glass ? -2.0f : virtual_eyepiece ? -1.0f : static_cast<float>(bits), sighting ? 0.0f : 1.0f,
						static_cast<float>(glass_debug.load(std::memory_order_relaxed)) },
					{ 1.0f, 0.12f, 0.06f, 1.0f },
					{ glass_arts[art_eye][0].anchor[0], glass_arts[art_eye][0].anchor[1], glass_arts[art_eye][0].span, glass_arts[art_eye][0].aspect },
					{ glass_arts[art_eye][1].anchor[0], glass_arts[art_eye][1].anchor[1], glass_arts[art_eye][1].span, glass_arts[art_eye][1].aspect },
					{ glass_arts[art_eye][2].anchor[0], glass_arts[art_eye][2].anchor[1], glass_arts[art_eye][2].span, glass_arts[art_eye][2].aspect },
					{ static_cast<float>(arts), picture_right[0], picture_right[1], picture_right[2] },
					{ picture_up[0], picture_up[1], picture_up[2], 0.0f },
				};
				std::memcpy(&clip[4][0], glass_constants, sizeof(glass_constants));
				// model_edge.z: the glass is solid (dark where no light comes through) only where it is this gun's measured eyepiece;
				// a disc at the catalog's typical place may float off the real one, so it shows what is behind it there.
				const float model_constants[3][4]{ { place.right, place.up, place.behind, model.exit_pupil },
					{ optic_model::edge(model), model.field, eyepiece_source == 2 ? 1.0f : 0.0f, 0.0f },
					{ eyepiece_centre[0], eyepiece_centre[1], eyepiece_centre[2], eyepiece_radius } };
				std::memcpy(&clip[16][0], model_constants, sizeof(model_constants));
				if (!fresh)
				{
					++glass_dark;
				}
				for (int k = 0; k < glass_max_arts; ++k)
				{
					glass_art_seen[k][0] = k < arts ? glass_arts[art_eye][k].span : 0.0f;
					glass_art_seen[k][1] = k < arts ? glass_arts[art_eye][k].aspect : 0.0f;
					glass_art_seen[k][2] = k < arts ? glass_arts[art_eye][k].anchor[0] : 0.0f;
					glass_art_seen[k][3] = k < arts ? glass_arts[art_eye][k].anchor[1] : 0.0f;
				}
				glass_quads_seen = quads;
				for (int k = 0; k < glass_max_quads; ++k)
				{
					glass_area_seen[k] = k < quads ? area[k] : 0;
				}
			}
			// The game's state, put back afterwards.
			ComPtr<ID3D11RenderTargetView> old_targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
			ComPtr<ID3D11DepthStencilView> old_depth_view;
			{
				ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
				ID3D11DepthStencilView* depth_view = nullptr;
				c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, &depth_view);
				for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
				{
					old_targets[i].Attach(targets[i]);
				}
				old_depth_view.Attach(depth_view);
			}
			D3D11_VIEWPORT old_viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
			UINT viewport_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
			c->RSGetViewports(&viewport_count, old_viewports);
			ComPtr<ID3D11DepthStencilState> depth;
			UINT reference = 0;
			c->OMGetDepthStencilState(&depth, &reference);
			ComPtr<ID3D11BlendState> blend;
			float factor[4]{};
			UINT sample_mask = 0;
			c->OMGetBlendState(&blend, factor, &sample_mask);
			ComPtr<ID3D11RasterizerState> raster;
			c->RSGetState(&raster);
			D3D11_PRIMITIVE_TOPOLOGY topology{};
			c->IAGetPrimitiveTopology(&topology);
			ComPtr<ID3D11InputLayout> layout;
			c->IAGetInputLayout(&layout);
			ComPtr<ID3D11VertexShader> vs;
			ComPtr<ID3D11PixelShader> ps;
			c->VSGetShader(&vs, nullptr, nullptr);
			c->PSGetShader(&ps, nullptr, nullptr);
			ComPtr<ID3D11DeviceContext1> c1;
			if (FAILED(c->QueryInterface(IID_PPV_ARGS(&c1))))
			{
				return false;
			}
			ComPtr<ID3D11Buffer> vs_cb, ps_cb;
			UINT vs_first = 0, vs_count = 0, ps_first = 0, ps_count = 0;
			c1->VSGetConstantBuffers1(0, 1, &vs_cb, &vs_first, &vs_count);
			c1->PSGetConstantBuffers1(0, 1, &ps_cb, &ps_first, &ps_count);
			ComPtr<ID3D11ShaderResourceView> srv;
			c->PSGetShaderResources(0, 1, &srv);
			ComPtr<ID3D11SamplerState> sampler;
			c->PSGetSamplers(0, 1, &sampler);
			ComPtr<ID3D11ShaderResourceView> srv_mask;
			c->PSGetShaderResources(1, 1, &srv_mask);
			ID3D11ShaderResourceView* old_arts[glass_max_arts]{};
			c->PSGetShaderResources(2, glass_max_arts, old_arts);

			c->UpdateSubresource(lens.corners.Get(), 0, nullptr, clip, 0, 0);
			c->IASetPrimitiveTopology(glass ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
			c->IASetInputLayout(nullptr);
			c->VSSetShader(glass ? lens.glass_vs.Get() : lens.vs.Get(), nullptr, 0);
			c->PSSetShader(glass ? lens.glass_ps.Get() : lens.ps.Get(), nullptr, 0);
			ID3D11Buffer* corners = lens.corners.Get();
			const UINT zero = 0, sixteen = 16;
			original_vs_set_constant_buffers1(c, 0, 1, &corners, &zero, &sixteen);
			if (glass)
			{
				const UINT thirty_two = 32;
				original_ps_set_constant_buffers1(c, 0, 1, &corners, &zero, &thirty_two);
				ID3D11ShaderResourceView* mask = lens_reticle.mask_view.Get();
				c->PSSetShaderResources(1, 1, &mask);
				const int art_eye = which == 1 ? 1 : 0;
				ID3D11ShaderResourceView* art_views[glass_max_arts]{};
				for (int k = 0; k < glass_art_count[art_eye]; ++k)
				{
					art_views[k] = glass_arts[art_eye][k].view.Get();
				}
				c->PSSetShaderResources(2, glass_max_arts, art_views);
			}
			ID3D11ShaderResourceView* view = fresh ? lens.view.Get() : nullptr;
			c->PSSetShaderResources(0, 1, &view);
			ID3D11SamplerState* linear = lens.sampler.Get();
			c->PSSetSamplers(0, 1, &linear);
			ID3D11RenderTargetView* own_target = lens.target_view.Get();
			c->OMSetRenderTargets(1, &own_target, nullptr);
			const D3D11_VIEWPORT whole{ 0.0f, 0.0f, static_cast<float>(target_desc.Width), static_cast<float>(target_desc.Height), 0.0f, 1.0f };
			c->RSSetViewports(1, &whole);
			c->OMSetBlendState(lens.blend.Get(), nullptr, 0xffffffff);
			c->OMSetDepthStencilState(nullptr, 0);
			c->RSSetState(lens.raster.Get());
			if (glass)
			{
				original_draw(c, 3, 0);
				++glass_composed;
				glass_shown_at = GetTickCount64();
				ID3D11ShaderResourceView* back_mask = srv_mask.Get();
				c->PSSetShaderResources(1, 1, &back_mask);
				c->PSSetShaderResources(2, glass_max_arts, old_arts);
			}
			else
			{
				original_draw(c, 4, 0);
				++lens_draws;
			}
			for (ID3D11ShaderResourceView* old_art : old_arts)
			{
				if (old_art)
				{
					old_art->Release();
				}
			}
			{
				ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
				for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
				{
					targets[i] = old_targets[i].Get();
				}
				c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, old_depth_view.Get());
			}
			c->RSSetViewports(viewport_count, old_viewports);

			c->IASetPrimitiveTopology(topology);
			c->IASetInputLayout(layout.Get());
			c->VSSetShader(vs.Get(), nullptr, 0);
			c->PSSetShader(ps.Get(), nullptr, 0);
			ID3D11Buffer* back_vs = vs_cb.Get();
			ID3D11Buffer* back_ps = ps_cb.Get();
			if (vs_count)
			{
				original_vs_set_constant_buffers1(c, 0, 1, &back_vs, &vs_first, &vs_count);
			}
			else
			{
				original_vs_set_constant_buffers1(c, 0, 1, &back_vs, nullptr, nullptr);
			}
			if (ps_count)
			{
				original_ps_set_constant_buffers1(c, 0, 1, &back_ps, &ps_first, &ps_count);
			}
			else
			{
				original_ps_set_constant_buffers1(c, 0, 1, &back_ps, nullptr, nullptr);
			}
			ID3D11ShaderResourceView* back_srv = srv.Get();
			c->PSSetShaderResources(0, 1, &back_srv);
			ID3D11SamplerState* back_sampler = sampler.Get();
			c->PSSetSamplers(0, 1, &back_sampler);
			c->OMSetBlendState(blend.Get(), factor, sample_mask);
			c->OMSetDepthStencilState(depth.Get(), reference);
			c->RSSetState(raster.Get());
			return true;
		}

		// sight_lens (#39, the BF3 single-player mod's lens, on the game's own reticle quad): the quad the game draws
		// on the optic's glass keeps its vertex shader, geometry, depth and stencil; only its pixel shader is ours.
		// Per pixel: the ray from this eye through it, its slope off the gun's sight line in the gun's own axes, and
		// the game's reticle art (the material's t3 alpha) looked up by that slope. So the reticle keeps its true
		// angular size at any distance from the eye, turns with the gun (not the head), and stays on what the sight
		// points at from anywhere behind the glass. Its size: the material's own size (ps cb1 float 8: 0.038 of the
		// screen height for the EOTech) at its zoom level's view (#140, lens_math::reticle_level_fov; red dots and holos
		// 40 degrees: 1.13 degrees of ring; sight_lens_fov of 10 or more overrides).
		std::atomic<bool> sight_lens_on{ true };
		std::atomic<float> sight_lens_fov{ 0.0f }; // #140: 0 = the zoom level's own view (lens_math::reticle_fov)
		std::atomic<float> sight_lens_brightness{ 4.0f };
		std::atomic<float> sight_lens_min_size{ 0.8f }; // AIM-22: degrees, lens_math::reticle_span_at_least
		std::atomic<std::uint64_t> lens_reticles{};
		std::atomic<float> lens_size_seen{};
		std::atomic<float> lens_span_seen{}; // #140: the art's span (slope) last used
		// #139 scope_glass: an optic whose selected level magnifies (a scope, a flipped magnifier; the power from the
		// game's zoom data, #138) shows the scope picture in its own glass. The game's lens quad of that optic draws
		// only a mask here (its own geometry, depth and stencil: so the rim and the hands cover it as they cover the
		// glass), with the reticle art in its second channel; right after the eye render the picture is composed into
		// the eye's image inside that mask (draw_lens_picture). The picture cannot come from the eye's own image: the
		// first-person gun is in the G-buffer (stencil 32) and lit together with the world, so every copy of the lit
		// image already holds the optic's own housing (S3 monitor check, re/notes/weapon.md). A reflex sight (power 1)
		// keeps the reticle-only lens above.
		const char lens_reticle_shader[] = R"(
cbuffer lens : register(b13)
{
	float4 view;   // viewport x, y, width, height
	float4 proj;   // x scale, y scale, the reticle's span (slope across the art), brightness
	float4 right;  // the gun's right, up and sight line in the eye's view space
	float4 up;
	float4 along;
	float4 colour;
	float4 place; // the art's point on the sight line (uv), its aspect (width / height) (lens_math::reticle_art_uv); w: 1 = research, the whole quad magenta
	float4 window; // #185: the sight line's point (the game's eye point) in view space; w: the optic's opening radius (0 = whole quad)
	float4 plane;  // x: the opening's distance ahead of that point along the sight line; z: research ring step (pipe reticlewindow)
};
// #185: the game's reticle quad is not on the glass: it lies farther down the gun and matches the window only from the
// game's own camera, so from an eye beside the line it reached past the housing (the owner: the reticle near the barrel's
// end). A pixel counts only where its ray passes through the optic's opening: a disc on the sight line, plane.x ahead.
bool in_window(float4 position, out float off)
{
	off = 0.0;
	if (window.w <= 0.0)
		return true;
	float2 ndc = float2((position.x - view.x) / view.z * 2.0 - 1.0, 1.0 - (position.y - view.y) / view.w * 2.0);
	float3 ray = float3(ndc.x / proj.x, ndc.y / proj.y, -1.0);
	float3 axis = normalize(along.xyz);
	float facing = dot(ray, axis);
	if (facing <= 1e-4)
		return false;
	float3 hit = ray * ((plane.x + dot(window.xyz, axis)) / facing);
	off = length(hit - window.xyz - axis * plane.x);
	return off <= window.w;
}
Texture2D art : register(t3);
SamplerState linear_clamp : register(s15);
float4 art_at(float4 position, out bool ahead)
{
	float2 ndc = float2((position.x - view.x) / view.z * 2.0 - 1.0, 1.0 - (position.y - view.y) / view.w * 2.0);
	float3 ray = float3(ndc.x / proj.x, ndc.y / proj.y, -1.0);
	float forward = dot(ray, along.xyz);
	ahead = forward > 0.0;
	float2 slope = float2(dot(ray, right.xyz), dot(ray, up.xyz)) / max(forward, 1e-6);
	float2 uv = place.xy + float2(slope.x / (proj.z * place.z), -slope.y / proj.z);
	return ahead && all(uv >= 0.0) && all(uv <= 1.0) ? art.SampleLevel(linear_clamp, uv, 0) : float4(0.0, 0.0, 0.0, 0.0);
}
// The art's own colour: its dark lines stay dark (the ACOG's crosshair, every scope's), its light marks (a holo's ring, the
// ACOG's chevron: white art) take the sight's colour.
float4 ps(float4 position : SV_Position) : SV_Target
{
	bool ahead;
	float4 a = art_at(position, ahead);
	float off;
	const bool inside = in_window(position, off);
	if (place.w > 0.5)
	{
		if (plane.z > 0.0) // research: rings every plane.z metres from the sight line at the opening, outside it blue
			return !inside ? float4(0.0, 0.0, 1.0, 1.0) : (frac(off / plane.z) < 0.15 ? float4(1.0, 1.0, 0.0, 1.0) : float4(1.0, 0.0, 1.0, 1.0));
		return !inside ? float4(0.0, 0.0, 1.0, 1.0) : a.a > 0.0 ? float4(0.0, 1.0, 0.0, 1.0) : float4(1.0, 0.0, 1.0, 1.0);
	}
	if (!inside || a.a <= 0.0)
		discard;
	return float4(a.rgb * colour.rgb * a.a * proj.w, a.a);
}
float4 mask(float4 position : SV_Position) : SV_Target
{
	bool ahead;
	float mark = art_at(position, ahead).a;
	if (up.w > 0.5) // a lens draw without the reticle art (the glass of a scope)
		mark = 0.0;
	float off;
	if (!ahead || !in_window(position, off))
		discard;
	return float4(exp2(colour.w) / 255.0, 0.0, 0.0, mark); // r: this quad's bit (blend add), a: the reticle (blend max)
}
// The quad's pixels within 3 of the sight line's point (counted by an occlusion query; writes nothing).
float4 probe(float4 position : SV_Position) : SV_Target
{
	if (along.z >= 0.0)
		discard;
	float2 at = float2(along.x / -along.z * proj.x, along.y / -along.z * proj.y);
	float2 pixel = float2(view.x + (at.x * 0.5 + 0.5) * view.z, view.y + (0.5 - at.y * 0.5) * view.w);
	if (length(position.xy - pixel) > 3.0)
		discard;
	return float4(0.0, 0.0, 0.0, 0.0);
}
)";

		// The optic's lens quad blends ONE / INV_SRC_ALPHA (every optic, #137 S1); the two additive 6-index quads
		// every gun also draws (ONE / ONE) are not a lens and get no glass.
		bool lens_quad_blend(ID3D11DeviceContext* c)
		{
			ComPtr<ID3D11BlendState> blend;
			float factor[4]{};
			UINT mask = 0;
			c->OMGetBlendState(&blend, factor, &mask);
			if (!blend)
			{
				return false;
			}
			D3D11_BLEND_DESC desc{};
			blend->GetDesc(&desc);
			return desc.RenderTarget[0].BlendEnable && desc.RenderTarget[0].SrcBlend == D3D11_BLEND_ONE && desc.RenderTarget[0].DestBlend == D3D11_BLEND_INV_SRC_ALPHA;
		}

		// #139: another lens draw of the optic than the reticle quad (S1: the ACOG's 30-index and the SRS's 24-index glass):
		// stencil-tested against ref 2, no depth write, the lens blend; cheap checks first (every small indexed draw).
		bool glass_lens_draw(ID3D11DeviceContext* c)
		{
			if (!glass_power(optic_power_now()))
			{
				return false;
			}
			ComPtr<ID3D11DepthStencilState> state;
			UINT reference = 0;
			c->OMGetDepthStencilState(&state, &reference);
			if (!state || reference != reticle_stencil)
			{
				return false;
			}
			D3D11_DEPTH_STENCIL_DESC desc{};
			state->GetDesc(&desc);
			return desc.StencilEnable && desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ZERO && lens_quad_blend(c);
		}

		// The mask target, the size of the bound target 0 (the game's depth buffer matches it).
		bool glass_mask_target(ID3D11DeviceContext* c)
		{
			ComPtr<ID3D11RenderTargetView> target;
			c->OMGetRenderTargets(1, &target, nullptr);
			if (!target)
			{
				return false;
			}
			ComPtr<ID3D11Resource> resource;
			target->GetResource(&resource);
			ComPtr<ID3D11Texture2D> texture;
			if (!resource || FAILED(resource.As(&texture)))
			{
				return false;
			}
			D3D11_TEXTURE2D_DESC desc{};
			texture->GetDesc(&desc);
			if (desc.SampleDesc.Count != 1)
			{
				return false;
			}
			D3D11_TEXTURE2D_DESC have{};
			if (lens_reticle.mask)
			{
				lens_reticle.mask->GetDesc(&have);
			}
			if (lens_reticle.mask && have.Width == desc.Width && have.Height == desc.Height)
			{
				return true;
			}
			ComPtr<ID3D11Device> device;
			c->GetDevice(&device);
			D3D11_TEXTURE2D_DESC mask{};
			mask.Width = desc.Width;
			mask.Height = desc.Height;
			mask.MipLevels = 1;
			mask.ArraySize = 1;
			mask.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			mask.SampleDesc.Count = 1;
			mask.Usage = D3D11_USAGE_DEFAULT;
			mask.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
			lens_reticle.mask.Reset();
			lens_reticle.mask_target.Reset();
			lens_reticle.mask_view.Reset();
			if (!device || FAILED(device->CreateTexture2D(&mask, nullptr, &lens_reticle.mask))
				|| FAILED(device->CreateRenderTargetView(lens_reticle.mask.Get(), nullptr, &lens_reticle.mask_target))
				|| FAILED(device->CreateShaderResourceView(lens_reticle.mask.Get(), nullptr, &lens_reticle.mask_view)))
			{
				log::write("eye pass: glass mask %ux%u failed", desc.Width, desc.Height);
				lens_reticle.mask.Reset();
				lens_reticle.mask_target.Reset();
				lens_reticle.mask_view.Reset();
				return false;
			}
			const float clear[4]{};
			c->ClearRenderTargetView(lens_reticle.mask_target.Get(), clear);
			log::write("eye pass: glass mask %ux%u", desc.Width, desc.Height);
			return true;
		}

		// The lens quad once more, into the mask: the game's vertex shader, geometry, depth and stencil, our mask PS.
		void draw_glass_mask(ID3D11DeviceContext* c, UINT count, UINT start, INT base, int quad)
		{
			// Each query is read back when it is issued again (the same quad two eye renders later).
			const auto prepare = [c](ComPtr<ID3D11Query>& query, bool& issued, std::uint64_t& result) {
				if (!query)
				{
					ComPtr<ID3D11Device> device;
					c->GetDevice(&device);
					const D3D11_QUERY_DESC desc{ D3D11_QUERY_OCCLUSION, 0 };
					if (device)
					{
						device->CreateQuery(&desc, &query);
					}
					issued = false;
				}
				UINT64 pixels = 0;
				if (query && issued && c->GetData(query.Get(), &pixels, sizeof(pixels), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK)
				{
					result = pixels;
				}
			};
			ComPtr<ID3D11Query>& query = lens_reticle.area[glass_eye][quad];
			bool& issued = lens_reticle.area_issued[glass_eye][quad];
			ComPtr<ID3D11Query>& line_query = lens_reticle.on_line[glass_eye][quad];
			bool& line_issued = lens_reticle.on_line_issued[glass_eye][quad];
			prepare(query, issued, glass_area[glass_eye][quad]);
			prepare(line_query, line_issued, glass_on_line[glass_eye][quad]);
			{
				ComPtr<ID3D11Buffer> index_buffer;
				DXGI_FORMAT format{};
				UINT offset = 0;
				c->IAGetIndexBuffer(&index_buffer, &format, &offset);
				glass_keys[glass_eye == 1 ? 1 : 0][quad] = { reinterpret_cast<std::uintptr_t>(index_buffer.Get()) ^ (static_cast<std::uint64_t>(offset) << 40), count, start, base };
			}
			ComPtr<ID3D11RenderTargetView> old_targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
			ComPtr<ID3D11DepthStencilView> old_depth_view;
			{
				ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
				ID3D11DepthStencilView* depth_view = nullptr;
				c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, &depth_view);
				for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
				{
					old_targets[i].Attach(targets[i]);
				}
				old_depth_view.Attach(depth_view);
			}
			ComPtr<ID3D11BlendState> blend;
			float factor[4]{};
			UINT sample_mask = 0;
			c->OMGetBlendState(&blend, factor, &sample_mask);
			ID3D11RenderTargetView* mask = lens_reticle.mask_target.Get();
			c->OMSetRenderTargets(1, &mask, old_depth_view.Get());
			c->OMSetBlendState(lens_reticle.mask_blend.Get(), nullptr, 0xffffffff);
			c->PSSetShader(lens_reticle.mask_ps.Get(), nullptr, 0);
			if (query)
			{
				c->Begin(query.Get());
			}
			original_draw_indexed(c, count, start, base);
			if (query)
			{
				c->End(query.Get());
				issued = true;
			}
			if (line_query)
			{
				c->OMSetBlendState(lens_reticle.probe_blend.Get(), nullptr, 0xffffffff);
				c->PSSetShader(lens_reticle.probe_ps.Get(), nullptr, 0);
				c->Begin(line_query.Get());
				original_draw_indexed(c, count, start, base);
				c->End(line_query.Get());
				line_issued = true;
			}
			ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
			for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
			{
				targets[i] = old_targets[i].Get();
			}
			c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, old_depth_view.Get());
			c->OMSetBlendState(blend.Get(), factor, sample_mask);
		}

		// art: the game's 6-index reticle quad (our reticle lens draws it); else another lens draw of the optic (a scope's
		// glass: drawn as the game draws it, and only marked into the glass mask; false when it is not wanted there).
		// O1: what the eyepiece finder needs from this eye render, when it wants a measurement: a magnifying optic, this eye
		// within 1.2 cm of the sight line and 2-25 cm behind the game's eye point.
		bool eyepiece_request_for(ID3D11DeviceContext* c, int which, eyepiece_request& request)
		{
			const std::uint64_t key = optic_key_now();
			if (!glass_power(optic_power_now()) || !eyepiece_finder_wants(key) || projection_sx <= 0.0f || projection_sy <= 0.0f || !world_projection_valid)
			{
				return false;
			}
			pose eye;
			{
				const std::lock_guard guard(lens_eye_lock);
				if (!lens_eye_valid)
				{
					return false;
				}
				eye = lens_eye;
			}
			float along[3]{}, line_up[3]{}, r[3]{}, u[3]{};
			{
				const std::lock_guard guard(lens_axes_lock);
				if (!lens_axes_valid)
				{
					return false;
				}
				std::memcpy(along, lens_along, sizeof(along));
				std::memcpy(line_up, lens_up, sizeof(line_up));
			}
			const float length = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
			if (length < 1e-4f || !lens_axes(along, line_up, r, u))
			{
				return false;
			}
			for (float& v : along)
			{
				v /= length;
			}
			const body::weapon_points points = body::latest_weapon_points();
			if (!points.has_sight || !points.has_root || GetTickCount64() - points.at > 250)
			{
				return false;
			}
			const float eye_shift = (which == 1 ? block_shift() : 0.0f) - lens_extra_dx[which == 1 ? 1 : 0].load(std::memory_order_relaxed);
			request = eyepiece_request{};
			request.key = key;
			to_view(eye, points.sight_eye, request.frame.eye_point);
			request.frame.eye_point[0] -= eye_shift;
			std::memcpy(request.frame.along, along, sizeof(along));
			std::memcpy(request.frame.right, r, sizeof(r));
			std::memcpy(request.frame.up, u, sizeof(u));
			float place[3]{};
			eyepiece_math::eye_in_frame(request.frame, place);
			if (!(place[0] < -0.02f && place[0] > -0.25f) || place[1] * place[1] + place[2] * place[2] > 0.012f * 0.012f)
			{
				return false;
			}
			D3D11_VIEWPORT viewport{};
			UINT viewports = 1;
			c->RSGetViewports(&viewports, &viewport);
			if (viewports != 1 || viewport.Width < 64.0f || viewport.Height < 64.0f)
			{
				return false;
			}
			request.viewport[0] = viewport.TopLeftX;
			request.viewport[1] = viewport.TopLeftY;
			request.viewport[2] = viewport.Width;
			request.viewport[3] = viewport.Height;
			request.sx = projection_sx;
			request.sy = projection_sy;
			request.depth_a = world_projection_copy[10];
			request.depth_b = world_projection_copy[14];
			// view -> gun: gun = conj(root) * (eye + eye_rotation * (v + shift) - root)
			const float conjugate[4]{ -points.root_rotation[0], -points.root_rotation[1], -points.root_rotation[2], points.root_rotation[3] };
			for (int k = 0; k < 3; ++k)
			{
				const float axis[3]{ k == 0 ? 1.0f : 0.0f, k == 1 ? 1.0f : 0.0f, k == 2 ? 1.0f : 0.0f };
				float local[3]{}, gun[3]{};
				rotate_by(eye.orientation, axis, local);
				rotate_by(conjugate, local, gun);
				for (int row = 0; row < 3; ++row)
				{
					request.view_to_gun[row][k] = gun[row];
				}
			}
			const float shift_view[3]{ eye_shift, 0.0f, 0.0f };
			float shifted[3]{}, offset[3]{}, translation[3]{};
			rotate_by(eye.orientation, shift_view, shifted);
			for (int i = 0; i < 3; ++i)
			{
				offset[i] = eye.position[i] + shifted[i] - points.root[i];
			}
			rotate_by(conjugate, offset, translation);
			for (int row = 0; row < 3; ++row)
			{
				request.view_to_gun[row][3] = translation[row];
			}
			return true;
		}

		// O3: the eyepiece disc's rim (eyepiece_math::disc_clip) as a triangle fan from its first point; the mask's green.
		const char eyepiece_disc_shader[] = R"(
cbuffer disc : register(b0)
{
	float4 rim[48];
};
float4 vs(uint id : SV_VertexID) : SV_Position
{
	uint corner = id % 3;
	return rim[corner == 0 ? 0 : id / 3 + corner];
}
float4 ps(float4 position : SV_Position) : SV_Target { return float4(0.0, 1.0, 0.0, 0.0); }
)";
		static_assert(eyepiece_math::disc_points == 48, "eyepiece_disc_shader's rim");

		bool eyepiece_disc_pipeline(ID3D11Device* device)
		{
			if (lens_reticle.disc_failed)
			{
				return false;
			}
			if (lens_reticle.disc_vs)
			{
				return true;
			}
			ComPtr<ID3DBlob> vs, ps, messages;
			D3D11_BUFFER_DESC buffer{};
			buffer.ByteWidth = 16 * eyepiece_math::disc_points;
			buffer.Usage = D3D11_USAGE_DEFAULT;
			buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			D3D11_BLEND_DESC blend{};
			blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_GREEN;
			D3D11_DEPTH_STENCIL_DESC depth{};
			depth.DepthEnable = TRUE;
			depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
			depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
			D3D11_RASTERIZER_DESC raster{};
			raster.FillMode = D3D11_FILL_SOLID;
			raster.CullMode = D3D11_CULL_NONE;
			raster.DepthClipEnable = FALSE;
			if (FAILED(D3DCompile(eyepiece_disc_shader, sizeof(eyepiece_disc_shader) - 1, "eyepiece_disc", nullptr, nullptr, "vs", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vs, &messages))
				|| FAILED(D3DCompile(eyepiece_disc_shader, sizeof(eyepiece_disc_shader) - 1, "eyepiece_disc", nullptr, nullptr, "ps", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &ps, &messages))
				|| FAILED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &lens_reticle.disc_vs))
				|| FAILED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &lens_reticle.disc_ps))
				|| FAILED(device->CreateBuffer(&buffer, nullptr, &lens_reticle.disc_constants))
				|| FAILED(device->CreateBlendState(&blend, &lens_reticle.disc_blend))
				|| FAILED(device->CreateDepthStencilState(&depth, &lens_reticle.disc_depth))
				|| FAILED(device->CreateRasterizerState(&raster, &lens_reticle.disc_raster)))
			{
				log::write("eye pass: eyepiece disc shader failed: %s", messages ? static_cast<const char*>(messages->GetBufferPointer()) : "");
				lens_reticle.disc_vs.Reset();
				lens_reticle.disc_failed = true;
				return false;
			}
			return true;
		}

		// O3: at the optic's first glass lens draw of an eye render, while the game's depth buffer holds the first-person gun, the
		// eyepiece disc into the glass mask's green: depth-tested (not written), so the gun, the hands and the rim in front of it
		// cover it. Where the glass is is then the catalog's (or this gun's measured) eyepiece, not the game's lens draws.
		void draw_eyepiece_disc(ID3D11DeviceContext* c, int which)
		{
			const int ring = which == 1 ? 1 : 0;
			if (eyepiece_disc_drawn[ring])
			{
				return;
			}
			if (!eyepiece_glass_on.load(std::memory_order_relaxed) || !world_projection_valid || projection_sx <= 0.0f || projection_sy <= 0.0f || !lens_reticle.mask_target)
			{
				eyepiece_disc_exit = 1;
				return;
			}
			pose eye;
			{
				const std::lock_guard guard(lens_eye_lock);
				if (!lens_eye_valid)
				{
					eyepiece_disc_exit = 2;
					return;
				}
				eye = lens_eye;
			}
			float along[3]{}, line_up[3]{}, r[3]{}, u[3]{};
			{
				const std::lock_guard guard(lens_axes_lock);
				if (!lens_axes_valid)
				{
					eyepiece_disc_exit = 2;
					return;
				}
				std::memcpy(along, lens_along, sizeof(along));
				std::memcpy(line_up, lens_up, sizeof(line_up));
			}
			const float length = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
			if (length < 1e-4f || !lens_axes(along, line_up, r, u))
			{
				eyepiece_disc_exit = 2;
				return;
			}
			for (float& v : along)
			{
				v /= length;
			}
			const float eye_shift = (which == 1 ? block_shift() : 0.0f) - lens_extra_dx[ring].load(std::memory_order_relaxed);
			float centre[3]{}, radius = 0.0f;
			const int source = eyepiece_in_view(eye, eye_shift, body::latest_weapon_points(), along, centre, radius);
			if (source < 1) // no eye point, or only the stand-in: the lens draws found on the line stay the glass
			{
				eyepiece_disc_exit = 3;
				return;
			}
			const eyepiece_math::projection projection{ projection_sx, projection_sy, world_projection_copy[10], world_projection_copy[14] };
			float rim[eyepiece_math::disc_points][4]{};
			if (!eyepiece_math::disc_clip(centre, along, r, radius, projection, eyepiece_disc_nearer, rim))
			{
				eyepiece_disc_exit = 4;
				return;
			}
			ComPtr<ID3D11Device> device;
			c->GetDevice(&device);
			ComPtr<ID3D11DeviceContext1> c1;
			if (!device || !eyepiece_disc_pipeline(device.Get()) || FAILED(c->QueryInterface(IID_PPV_ARGS(&c1))))
			{
				eyepiece_disc_exit = 5;
				return;
			}
			// The game's state, put back afterwards.
			ComPtr<ID3D11RenderTargetView> old_targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
			ComPtr<ID3D11DepthStencilView> old_depth_view;
			{
				ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
				ID3D11DepthStencilView* depth_view = nullptr;
				c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, &depth_view);
				for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
				{
					old_targets[i].Attach(targets[i]);
				}
				old_depth_view.Attach(depth_view);
			}
			if (!old_depth_view)
			{
				eyepiece_disc_exit = 6;
				return;
			}
			ComPtr<ID3D11BlendState> blend;
			float factor[4]{};
			UINT sample_mask = 0;
			c->OMGetBlendState(&blend, factor, &sample_mask);
			ComPtr<ID3D11DepthStencilState> depth;
			UINT reference = 0;
			c->OMGetDepthStencilState(&depth, &reference);
			ComPtr<ID3D11RasterizerState> raster;
			c->RSGetState(&raster);
			D3D11_PRIMITIVE_TOPOLOGY topology{};
			c->IAGetPrimitiveTopology(&topology);
			ComPtr<ID3D11InputLayout> layout;
			c->IAGetInputLayout(&layout);
			ComPtr<ID3D11VertexShader> vs;
			ComPtr<ID3D11PixelShader> ps;
			c->VSGetShader(&vs, nullptr, nullptr);
			c->PSGetShader(&ps, nullptr, nullptr);
			ComPtr<ID3D11Buffer> vs_cb;
			UINT vs_first = 0, vs_count = 0;
			c1->VSGetConstantBuffers1(0, 1, &vs_cb, &vs_first, &vs_count);

			c->UpdateSubresource(lens_reticle.disc_constants.Get(), 0, nullptr, rim, 0, 0);
			ID3D11RenderTargetView* mask = lens_reticle.mask_target.Get();
			c->OMSetRenderTargets(1, &mask, old_depth_view.Get());
			c->OMSetBlendState(lens_reticle.disc_blend.Get(), nullptr, 0xffffffff);
			c->OMSetDepthStencilState(lens_reticle.disc_depth.Get(), 0);
			c->RSSetState(lens_reticle.disc_raster.Get());
			c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			c->IASetInputLayout(nullptr);
			c->VSSetShader(lens_reticle.disc_vs.Get(), nullptr, 0);
			c->PSSetShader(lens_reticle.disc_ps.Get(), nullptr, 0);
			ID3D11Buffer* own = lens_reticle.disc_constants.Get();
			const UINT zero = 0, constants = eyepiece_math::disc_points;
			original_vs_set_constant_buffers1(c, 0, 1, &own, &zero, &constants);
			original_draw(c, 3 * (eyepiece_math::disc_points - 2), 0);

			ID3D11Buffer* back_vs = vs_cb.Get();
			if (vs_count)
			{
				original_vs_set_constant_buffers1(c, 0, 1, &back_vs, &vs_first, &vs_count);
			}
			else
			{
				original_vs_set_constant_buffers1(c, 0, 1, &back_vs, nullptr, nullptr);
			}
			c->VSSetShader(vs.Get(), nullptr, 0);
			c->PSSetShader(ps.Get(), nullptr, 0);
			c->IASetInputLayout(layout.Get());
			c->IASetPrimitiveTopology(topology);
			c->RSSetState(raster.Get());
			c->OMSetDepthStencilState(depth.Get(), reference);
			c->OMSetBlendState(blend.Get(), factor, sample_mask);
			{
				ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
				for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
				{
					targets[i] = old_targets[i].Get();
				}
				c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, old_depth_view.Get());
			}
			eyepiece_disc_drawn[ring] = true;
			eyepiece_disc_source = source;
			eyepiece_disc_exit = 0;
			++eyepiece_discs;
		}

		bool draw_reticle_lens(ID3D11DeviceContext* c, UINT count, UINT start, INT base, bool art = true)
		{
			{
				// Research (pipe depthprobe optic ... eye): the eye render's depth-stencil at the optic's lens draws, which
				// (unlike the HUD's) holds the first-person gun. O1: the eyepiece finder reads it there too.
				ComPtr<ID3D11DepthStencilView> depth_view;
				c->OMGetRenderTargets(0, nullptr, &depth_view);
				aim_depth_capture_eye(c, depth_view.Get(), glass_eye);
				eyepiece_request request;
				const bool wanted = depth_view && eyepiece_request_for(c, glass_eye, request);
				eyepiece_finder_step(c, depth_view.Get(), wanted ? &request : nullptr);
			}
			if (!art && !(glass_power(optic_power_now()) && glass_quads < glass_max_quads))
			{
				return false;
			}
			float along[3]{}, up[3]{};
			{
				const std::lock_guard guard(lens_axes_lock);
				if (!lens_axes_valid)
				{
					return false;
				}
				std::memcpy(along, lens_along, sizeof(along));
				std::memcpy(up, lens_up, sizeof(up));
			}
			if (projection_sx <= 0.0f || projection_sy <= 0.0f)
			{
				return false;
			}
			ComPtr<ID3D11Device> device;
			c->GetDevice(&device);
			if (lens_reticle.failed || !device)
			{
				return false;
			}
			if (lens_reticle.device.Get() != device.Get() || !lens_reticle.ps)
			{
				lens_reticle = {};
				lens_reticle.device = device;
				ComPtr<ID3DBlob> code, mask_code, probe_code, messages;
				D3D11_BLEND_DESC probe_blend{};
				probe_blend.RenderTarget[0].RenderTargetWriteMask = 0;
				D3D11_BLEND_DESC mask_blend{};
				mask_blend.RenderTarget[0].BlendEnable = TRUE;
				mask_blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
				mask_blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
				mask_blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
				mask_blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
				mask_blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
				mask_blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MAX;
				mask_blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_ALPHA;
				D3D11_BUFFER_DESC buffer{};
				buffer.ByteWidth = 16 * 16;
				buffer.Usage = D3D11_USAGE_DEFAULT;
				buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
				D3D11_SAMPLER_DESC sampler{};
				sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
				sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
				sampler.MaxLOD = D3D11_FLOAT32_MAX;
				if (FAILED(D3DCompile(lens_reticle_shader, sizeof(lens_reticle_shader) - 1, "lens_reticle", nullptr, nullptr, "ps", "ps_5_0",
						D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &messages))
					|| FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &lens_reticle.ps))
					|| FAILED(D3DCompile(lens_reticle_shader, sizeof(lens_reticle_shader) - 1, "lens_reticle", nullptr, nullptr, "mask", "ps_5_0",
						D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &mask_code, &messages))
					|| FAILED(device->CreatePixelShader(mask_code->GetBufferPointer(), mask_code->GetBufferSize(), nullptr, &lens_reticle.mask_ps))
					|| FAILED(device->CreateBlendState(&mask_blend, &lens_reticle.mask_blend))
					|| FAILED(D3DCompile(lens_reticle_shader, sizeof(lens_reticle_shader) - 1, "lens_reticle", nullptr, nullptr, "probe", "ps_5_0",
						D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &probe_code, &messages))
					|| FAILED(device->CreatePixelShader(probe_code->GetBufferPointer(), probe_code->GetBufferSize(), nullptr, &lens_reticle.probe_ps))
					|| FAILED(device->CreateBlendState(&probe_blend, &lens_reticle.probe_blend))
					|| FAILED(device->CreateBuffer(&buffer, nullptr, &lens_reticle.constants))
					|| FAILED(device->CreateSamplerState(&sampler, &lens_reticle.sampler)))
				{
					log::write("eye pass: lens reticle shader failed: %s", messages ? static_cast<const char*>(messages->GetBufferPointer()) : "");
					lens_reticle.failed = true;
					return false;
				}
			}
			ComPtr<ID3D11DeviceContext1> c1;
			if (FAILED(c->QueryInterface(IID_PPV_ARGS(&c1))))
			{
				return false;
			}
			// The art as the material has it (its height as a fraction of the screen height, aspect, the point on the sight
			// line), from its ps cb1.
			reticle_material material_art;
			{
				ComPtr<ID3D11Buffer> material;
				UINT first = 0, number = 0;
				c1->PSGetConstantBuffers1(1, 1, &material, &first, &number);
				float block[20]{};
				if (material && read_arena_block(material.Get(), first, 5, block))
				{
					material_art = read_reticle_material(block);
					if (art && glass_eye == 0 && glass_debug.load(std::memory_order_relaxed) != 0) // research only (pipe glassdebug)
					{
						note_material_seen(c, c1.Get(), block);
					}
				}
			}
			const float size = material_art.size;
			if (art)
			{
				lens_size_seen = size;
			}
			// A scope's own reticle (no material: the quad of its model). Seen only through its glass, so it is kept for the
			// glass and not drawn on the lens quads (where it would sit at a made-up size on the scope's front).
			if (art && !material_art.known)
			{
				const float scope_power = optic_power_now();
				reticle_material scope_art;
				if (glass_power(scope_power) && scope_art_for_draw(c, count, start, base, scope_art))
				{
					const float level_fov = optic_level_fov_now();
					note_glass_art(c, scope_art, glass_reticle_span(scope_art_span(scope_art.aspect, level_fov > 0.5f ? level_fov : 10.0f), scope_power));
					++scope_arts_noted;
					return true;
				}
			}
			D3D11_VIEWPORT viewport{};
			UINT viewports = 1;
			c->RSGetViewports(&viewports, &viewport);
			if (viewports != 1 || viewport.Width < 16.0f)
			{
				return false;
			}
			float r[3]{}, u[3]{};
			if (!lens_axes(along, up, r, u))
			{
				return false;
			}
			// #185: the optic's opening around the sight line (none known: the whole quad, as before).
			float window_origin[3]{}, window_distance = 0.0f, window_radius = 0.0f;
			if (!reticle_window(glass_eye, along, window_origin, window_distance, window_radius))
			{
				window_radius = 0.0f;
			}
			// #139: a magnifying level with a fresh scope picture: this quad only marks the glass (draw_glass_mask).
			const float power = optic_power_now();
			glass_power_seen = power;
			bool glass = glass_power(power) && lens_quad_blend(c);
			if (glass)
			{
				// O2: marked with or without a picture ready (draw_lens_picture shows the glass dark without one).
				const scope_image picture = latest_scope_image();
				if (!picture.texture || GetTickCount64() - picture.at > 200)
				{
					++glass_no_picture;
				}
				if (!glass_mask_target(c))
				{
					glass = false;
				}
			}
			if (glass && glass_quads >= glass_max_quads)
			{
				glass = false;
			}
			if (!art && !glass)
			{
				return false;
			}
			if (!art)
			{
				original_draw_indexed(c, count, start, base); // the game's own glass, as it draws it
			}
			// #140: the art sized for the selected zoom level's own view (the setting overrides).
			// AIM-22: a red dot's or holo's art at least sight_lens_min_size across; a magnifying optic's keeps its true size.
			const float true_span = reticle_span(size, reticle_fov(sight_lens_fov.load(std::memory_order_relaxed), optic_level_fov_now()));
			const float span = glass_power(power) ? true_span : reticle_span_at_least(true_span, sight_lens_min_size.load(std::memory_order_relaxed));
			if (art)
			{
				lens_span_seen = span;
			}
			float constants[16][4]{
				{ viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height },
				{ projection_sx, projection_sy, span, sight_lens_brightness.load(std::memory_order_relaxed) },
				{ r[0], r[1], r[2], 0.0f },
				{ u[0], u[1], u[2], art ? 0.0f : 1.0f }, // w: 1 = no reticle art in this draw
				{ along[0], along[1], along[2], 0.0f },
				{ 1.0f, 0.12f, 0.06f, glass ? static_cast<float>(glass_quads) : 1.0f }, // w: the mask bit of this quad
				{ material_art.anchor[0], material_art.anchor[1], material_art.aspect, glass_debug.load(std::memory_order_relaxed) == 3 ? 1.0f : 0.0f },
				{ window_origin[0], window_origin[1], window_origin[2], window_radius },
				{ window_distance, 0.0f, reticle_window_rings.load(std::memory_order_relaxed), 0.0f },
			};
			// The optic's own reticle art, for the glass's picture (draw_lens_picture samples it by the same slope).
			if (art && material_art.known && glass_power(power))
			{
				note_glass_art(c, material_art, glass_reticle_span(span, power));
			}
			c->UpdateSubresource(lens_reticle.constants.Get(), 0, nullptr, constants, 0, 0);
			ComPtr<ID3D11PixelShader> old_ps;
			c->PSGetShader(&old_ps, nullptr, nullptr);
			ComPtr<ID3D11Buffer> old_cb;
			UINT old_first = 0, old_count = 0;
			c1->PSGetConstantBuffers1(13, 1, &old_cb, &old_first, &old_count);
			ComPtr<ID3D11SamplerState> old_sampler;
			c->PSGetSamplers(15, 1, &old_sampler);
			ID3D11Buffer* own = lens_reticle.constants.Get();
			const UINT zero = 0, sixteen = 16;
			original_ps_set_constant_buffers1(c, 13, 1, &own, &zero, &sixteen);
			ID3D11SamplerState* linear = lens_reticle.sampler.Get();
			c->PSSetSamplers(15, 1, &linear);
			// The reticle lens as before; when this quad may be the glass, also into the mask (the composed glass then
			// covers this reticle with its own; an optic whose lens quads are off its line keeps this one).
			if (art)
			{
				c->PSSetShader(lens_reticle.ps.Get(), nullptr, 0);
				original_draw_indexed(c, count, start, base);
				++lens_reticles;
			}
			if (glass)
			{
				// Through the glass the art is magnified with the world (glass_reticle_span).
				constants[1][2] = glass_reticle_span(span, power);
				c->UpdateSubresource(lens_reticle.constants.Get(), 0, nullptr, constants, 0, 0);
				draw_glass_mask(c, count, start, base, glass_quads);
				++glass_quads;
				++glass_masks;
			}
			if (glass)
			{
				draw_eyepiece_disc(c, glass_eye);
			}
			c->PSSetShader(old_ps.Get(), nullptr, 0);
			ID3D11Buffer* back = old_cb.Get();
			if (old_count)
			{
				original_ps_set_constant_buffers1(c, 13, 1, &back, &old_first, &old_count);
			}
			else
			{
				original_ps_set_constant_buffers1(c, 13, 1, &back, nullptr, nullptr);
			}
			ID3D11SamplerState* back_sampler = old_sampler.Get();
			c->PSSetSamplers(15, 1, &back_sampler);
			return true;
		}

		// Research (pipe "reticle grab <folder>", #39 BF3-style lens): at the next first-eye reticle quad, its pixel
		// shader's textures rendered out as RGBA8 (<folder>\srvN_WxH.rgba), and an info file with the textures'
		// formats, the VS and PS constant buffer bindings with their first 64 floats, and the quad's indices and
		// vertices.
		std::atomic<int> grab_state{}; // 1 armed, 2 done, 3 failed
		// "reticle grab <folder> <count> <start> <dest blend>": instead, the eye render's lens-state draw (stencil reference 2,
		// no depth write, blended) with that index count, start and destination blend (2 ONE, 6 INV_SRC_ALPHA).
		std::atomic<UINT> grab_count{};
		std::atomic<UINT> grab_start{};
		std::atomic<UINT> grab_dest{};
		std::atomic<UINT> grab_nth{}; // the nth such draw of the first eye's render (0 the first)
		UINT grab_matches{};          // render thread: such draws so far in this first-eye render

		bool grab_selected(ID3D11DeviceContext* c, UINT count, UINT start)
		{
			if (grab_count.load(std::memory_order_relaxed) != count || grab_start.load(std::memory_order_relaxed) != start || glass_eye != 0)
			{
				return false;
			}
			ComPtr<ID3D11DepthStencilState> state;
			UINT reference = 0;
			c->OMGetDepthStencilState(&state, &reference);
			ComPtr<ID3D11BlendState> blend;
			float factor[4]{};
			UINT sample_mask = 0;
			c->OMGetBlendState(&blend, factor, &sample_mask);
			if (!state || !blend || reference != reticle_stencil)
			{
				return false;
			}
			D3D11_DEPTH_STENCIL_DESC desc{};
			state->GetDesc(&desc);
			D3D11_BLEND_DESC blending{};
			blend->GetDesc(&blending);
			if (desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO || !blending.RenderTarget[0].BlendEnable
				|| static_cast<UINT>(blending.RenderTarget[0].DestBlend) != grab_dest.load(std::memory_order_relaxed))
			{
				return false;
			}
			return grab_matches++ == grab_nth.load(std::memory_order_relaxed);
		}
		std::string grab_folder;
		std::string grab_result;
		const char grab_shader[] = R"(
Texture2D picture : register(t0);
float4 vs(uint id : SV_VertexID) : SV_Position
{
	float2 p = float2((id << 1) & 2, id & 2);
	return float4(p * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float4 ps(float4 position : SV_Position) : SV_Target { return picture.Load(int3(position.xy, 0)); }
)";

		bool copy_buffer_bytes(ID3D11DeviceContext* c, ID3D11Buffer* buffer, UINT offset, UINT bytes, std::vector<std::uint8_t>& out)
		{
			out.clear();
			if (!buffer || bytes == 0)
			{
				return false;
			}
			D3D11_BUFFER_DESC desc{};
			buffer->GetDesc(&desc);
			if (offset >= desc.ByteWidth)
			{
				return false;
			}
			bytes = std::min(bytes, desc.ByteWidth - offset);
			ComPtr<ID3D11Device> device;
			c->GetDevice(&device);
			D3D11_BUFFER_DESC staging{};
			staging.ByteWidth = (bytes + 15) & ~15u;
			staging.Usage = D3D11_USAGE_STAGING;
			staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			ComPtr<ID3D11Buffer> copy;
			if (FAILED(device->CreateBuffer(&staging, nullptr, &copy)))
			{
				return false;
			}
			const D3D11_BOX box{ offset, 0, 0, offset + bytes, 1, 1 };
			c->CopySubresourceRegion(copy.Get(), 0, 0, 0, 0, buffer, 0, &box);
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(original_map(c, copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			{
				return false;
			}
			out.assign(static_cast<const std::uint8_t*>(mapped.pData), static_cast<const std::uint8_t*>(mapped.pData) + bytes);
			c->Unmap(copy.Get(), 0);
			return true;
		}

		// One shader resource rendered into an RGBA8 target of its size and written raw. The state it changes is
		// put back by the caller's grab.
		bool save_resource_view(ID3D11DeviceContext* c, ID3D11ShaderResourceView* view, const std::string& prefix, std::string& note)
		{
			D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
			view->GetDesc(&desc);
			ComPtr<ID3D11Resource> resource;
			view->GetResource(&resource);
			ComPtr<ID3D11Texture2D> texture;
			char text[256];
			if (desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || FAILED(resource.As(&texture)))
			{
				std::snprintf(text, sizeof(text), "view dimension %d format %d (not saved)", static_cast<int>(desc.ViewDimension), static_cast<int>(desc.Format));
				note = text;
				return false;
			}
			D3D11_TEXTURE2D_DESC t{};
			texture->GetDesc(&t);
			const UINT w = std::max(1u, t.Width >> desc.Texture2D.MostDetailedMip), h = std::max(1u, t.Height >> desc.Texture2D.MostDetailedMip);
			std::snprintf(text, sizeof(text), "texture %ux%u mips %u format %d view format %d most detailed mip %u", t.Width, t.Height, t.MipLevels,
				static_cast<int>(t.Format), static_cast<int>(desc.Format), desc.Texture2D.MostDetailedMip);
			note = text;
			if (w > 4096 || h > 4096)
			{
				return false;
			}
			ComPtr<ID3D11Device> device;
			c->GetDevice(&device);
			static ComPtr<ID3D11VertexShader> vs;
			static ComPtr<ID3D11PixelShader> ps;
			if (!ps)
			{
				ComPtr<ID3DBlob> vs_code, ps_code, messages;
				if (FAILED(D3DCompile(grab_shader, sizeof(grab_shader) - 1, "grab", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs_code, &messages))
					|| FAILED(D3DCompile(grab_shader, sizeof(grab_shader) - 1, "grab", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps_code, &messages))
					|| FAILED(device->CreateVertexShader(vs_code->GetBufferPointer(), vs_code->GetBufferSize(), nullptr, &vs))
					|| FAILED(device->CreatePixelShader(ps_code->GetBufferPointer(), ps_code->GetBufferSize(), nullptr, &ps)))
				{
					return false;
				}
			}
			D3D11_TEXTURE2D_DESC target_desc{};
			target_desc.Width = w;
			target_desc.Height = h;
			target_desc.MipLevels = 1;
			target_desc.ArraySize = 1;
			target_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			target_desc.SampleDesc.Count = 1;
			target_desc.Usage = D3D11_USAGE_DEFAULT;
			target_desc.BindFlags = D3D11_BIND_RENDER_TARGET;
			ComPtr<ID3D11Texture2D> target;
			ComPtr<ID3D11RenderTargetView> target_view;
			D3D11_TEXTURE2D_DESC staging_desc = target_desc;
			staging_desc.Usage = D3D11_USAGE_STAGING;
			staging_desc.BindFlags = 0;
			staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			ComPtr<ID3D11Texture2D> staging;
			if (FAILED(device->CreateTexture2D(&target_desc, nullptr, &target)) || FAILED(device->CreateRenderTargetView(target.Get(), nullptr, &target_view))
				|| FAILED(device->CreateTexture2D(&staging_desc, nullptr, &staging)))
			{
				return false;
			}
			ID3D11RenderTargetView* rtv = target_view.Get();
			c->OMSetRenderTargets(1, &rtv, nullptr);
			const D3D11_VIEWPORT viewport{ 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f };
			c->RSSetViewports(1, &viewport);
			c->RSSetState(nullptr);
			c->OMSetBlendState(nullptr, nullptr, 0xffffffff);
			c->OMSetDepthStencilState(nullptr, 0);
			c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			c->IASetInputLayout(nullptr);
			c->VSSetShader(vs.Get(), nullptr, 0);
			c->PSSetShader(ps.Get(), nullptr, 0);
			c->PSSetShaderResources(0, 1, &view);
			original_draw(c, 3, 0);
			c->CopyResource(staging.Get(), target.Get());
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(original_map(c, staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			{
				return false;
			}
			char name[64];
			std::snprintf(name, sizeof(name), "_%ux%u.rgba", w, h);
			std::ofstream file(prefix + name, std::ios::binary);
			for (UINT row = 0; row < h; ++row)
			{
				file.write(static_cast<const char*>(mapped.pData) + static_cast<std::size_t>(row) * mapped.RowPitch, static_cast<std::streamsize>(w) * 4);
			}
			c->Unmap(staging.Get(), 0);
			return static_cast<bool>(file);
		}

		void grab_reticle(ID3D11DeviceContext* c, UINT count, UINT start, INT base)
		{
			ComPtr<ID3D11DeviceContext1> c1;
			if (FAILED(c->QueryInterface(IID_PPV_ARGS(&c1))))
			{
				grab_state = 3;
				return;
			}
			std::string info;
			char line[512];
			// Constant buffers first (nothing is changed yet).
			for (int stage = 0; stage < 2; ++stage)
			{
				ID3D11Buffer* buffers[8]{};
				UINT first[8]{}, number[8]{};
				if (stage == 0)
				{
					c1->VSGetConstantBuffers1(0, 8, buffers, first, number);
				}
				else
				{
					c1->PSGetConstantBuffers1(0, 8, buffers, first, number);
				}
				for (UINT slot = 0; slot < 8; ++slot)
				{
					if (!buffers[slot])
					{
						continue;
					}
					D3D11_BUFFER_DESC bd{};
					buffers[slot]->GetDesc(&bd);
					std::snprintf(line, sizeof(line), "%s cb%u buffer %p bytes %u first %u count %u\n", stage == 0 ? "vs" : "ps", slot, static_cast<void*>(buffers[slot]),
						bd.ByteWidth, first[slot], number[slot]);
					info += line;
					std::vector<std::uint8_t> bytes;
					if (copy_buffer_bytes(c, buffers[slot], first[slot] * 16, 64 * 4, bytes))
					{
						info += "   ";
						for (std::size_t i = 0; i + 4 <= bytes.size(); i += 4)
						{
							float f{};
							std::memcpy(&f, bytes.data() + i, 4);
							std::snprintf(line, sizeof(line), "%s%.5g", i ? " " : "", f);
							info += line;
						}
						info += "\n";
					}
					buffers[slot]->Release();
				}
			}
			// The quad's indices and vertices.
			{
				ComPtr<ID3D11Buffer> index_buffer;
				DXGI_FORMAT format{};
				UINT index_offset = 0;
				c->IAGetIndexBuffer(&index_buffer, &format, &index_offset);
				ID3D11Buffer* vertex_buffer = nullptr;
				UINT stride = 0, vertex_offset = 0;
				c->IAGetVertexBuffers(0, 1, &vertex_buffer, &stride, &vertex_offset);
				const UINT index_size = format == DXGI_FORMAT_R32_UINT ? 4 : 2;
				std::vector<std::uint8_t> indices, vertices;
				if (copy_buffer_bytes(c, index_buffer.Get(), index_offset + start * index_size, count * index_size, indices))
				{
					UINT highest = 0;
					info += "indices";
					for (UINT i = 0; i < count; ++i)
					{
						UINT value = 0;
						std::memcpy(&value, indices.data() + i * index_size, index_size);
						highest = std::max(highest, value);
						std::snprintf(line, sizeof(line), " %u", value);
						info += line;
					}
					std::snprintf(line, sizeof(line), " (base %d, stride %u)\n", base, stride);
					info += line;
					if (vertex_buffer && stride && copy_buffer_bytes(c, vertex_buffer, vertex_offset + static_cast<UINT>(base) * stride, (highest + 1) * stride, vertices))
					{
						for (UINT v = 0; v * stride < vertices.size(); ++v)
						{
							std::snprintf(line, sizeof(line), "vertex %u:", v);
							info += line;
							for (UINT i = 0; i + 4 <= stride; i += 4)
							{
								float f{};
								std::memcpy(&f, vertices.data() + v * stride + i, 4);
								std::snprintf(line, sizeof(line), " %.5g", f);
								info += line;
							}
							info += " | hex";
							for (UINT i = 0; i < stride; ++i)
							{
								std::snprintf(line, sizeof(line), "%s%02x", i % 4 ? "" : " ", vertices[v * stride + i]);
								info += line;
							}
							info += "\n";
						}
					}
				}
				if (vertex_buffer)
				{
					vertex_buffer->Release();
				}
			}
			// The textures, with the state put back afterwards.
			ComPtr<ID3D11RenderTargetView> old_targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
			ComPtr<ID3D11DepthStencilView> old_depth;
			{
				ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
				ID3D11DepthStencilView* depth_view = nullptr;
				c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, &depth_view);
				for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
				{
					old_targets[i].Attach(targets[i]);
				}
				old_depth.Attach(depth_view);
			}
			D3D11_VIEWPORT old_viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
			UINT viewport_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
			c->RSGetViewports(&viewport_count, old_viewports);
			ComPtr<ID3D11RasterizerState> raster;
			c->RSGetState(&raster);
			ComPtr<ID3D11BlendState> blend;
			float factor[4]{};
			UINT sample_mask = 0;
			c->OMGetBlendState(&blend, factor, &sample_mask);
			ComPtr<ID3D11DepthStencilState> depth;
			UINT reference = 0;
			c->OMGetDepthStencilState(&depth, &reference);
			D3D11_PRIMITIVE_TOPOLOGY topology{};
			c->IAGetPrimitiveTopology(&topology);
			ComPtr<ID3D11InputLayout> layout;
			c->IAGetInputLayout(&layout);
			ComPtr<ID3D11VertexShader> vs;
			ComPtr<ID3D11PixelShader> ps;
			c->VSGetShader(&vs, nullptr, nullptr);
			c->PSGetShader(&ps, nullptr, nullptr);
			ID3D11ShaderResourceView* views[8]{};
			c->PSGetShaderResources(0, 8, views);
			for (UINT slot = 0; slot < 8; ++slot)
			{
				if (!views[slot])
				{
					continue;
				}
				std::string note;
				const bool saved = save_resource_view(c, views[slot], grab_folder + "\\srv" + std::to_string(slot), note);
				std::snprintf(line, sizeof(line), "ps t%u %p: %s%s\n", slot, static_cast<void*>(views[slot]), note.c_str(), saved ? " (saved)" : "");
				info += line;
			}
			c->PSSetShaderResources(0, 8, views);
			for (ID3D11ShaderResourceView* v : views)
			{
				if (v)
				{
					v->Release();
				}
			}
			{
				ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
				for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
				{
					targets[i] = old_targets[i].Get();
				}
				c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, old_depth.Get());
			}
			c->RSSetViewports(viewport_count, old_viewports);
			c->RSSetState(raster.Get());
			c->OMSetBlendState(blend.Get(), factor, sample_mask);
			c->OMSetDepthStencilState(depth.Get(), reference);
			c->IASetPrimitiveTopology(topology);
			c->IASetInputLayout(layout.Get());
			c->VSSetShader(vs.Get(), nullptr, 0);
			c->PSSetShader(ps.Get(), nullptr, 0);
			std::ofstream file(grab_folder + "\\reticle.txt");
			file << info;
			grab_result = "reticle grab: written to " + grab_folder;
			grab_state = 2;
		}

		// A draw marker in the probe (stage 'D', slot = index count) ties bindings to draws.
		// O4 (setting gun_depth_clamp): the first-person draws (the gun and the arms: stencil reference 32, always, replace;
		// 23 of an eye render's draws in the Prologue) keep what is nearer than the game's near plane (6 cm: depth =
		// 1 - 0.06 / distance) instead of losing it: an eye pressed to an optic as to a real one (an ACOG's eye relief is
		// 3.8 cm) saw its housing sliced open from 5 cm. Their rasteriser state is swapped for a copy without depth clipping,
		// so that part is drawn at the plane's depth. Not the near plane itself: Great Destroyer's 1 cm one made far
		// mountains and the sun's glare flicker in the 24-bit depth (bf3-vr-gd views.cpp, reverted there).
		std::atomic<bool> gun_depth_clamp_on{ true };
		std::atomic<std::uint64_t> gun_depth_clamped{};
		struct clamp_cache
		{
			ID3D11DepthStencilState* state{};
			UINT reference{};
			bool first_person{};
			struct raster
			{
				ID3D11RasterizerState* original{};
				ComPtr<ID3D11RasterizerState> clamped;
			} rasters[16];
			int next{};
		} clamp; // render thread

		class depth_clamp_scope
		{
		public:
			explicit depth_clamp_scope(ID3D11DeviceContext* c)
			{
				if (!in_eye_render || scope_rendering || !gun_depth_clamp_on.load(std::memory_order_relaxed))
				{
					return;
				}
				ComPtr<ID3D11DepthStencilState> state;
				UINT reference = 0;
				c->OMGetDepthStencilState(&state, &reference);
				if (!state)
				{
					return;
				}
				if (state.Get() != clamp.state || reference != clamp.reference)
				{
					D3D11_DEPTH_STENCIL_DESC d{};
					state->GetDesc(&d);
					clamp.state = state.Get();
					clamp.reference = reference;
					clamp.first_person = reference == 32 && d.StencilEnable && (d.StencilWriteMask & 0x20) != 0 && d.FrontFace.StencilFunc == D3D11_COMPARISON_ALWAYS
						&& d.FrontFace.StencilPassOp == D3D11_STENCIL_OP_REPLACE;
				}
				if (!clamp.first_person)
				{
					return;
				}
				c->RSGetState(&old_);
				ID3D11RasterizerState* clamped = clamped_for(c, old_.Get());
				if (clamped)
				{
					c_ = c;
					c->RSSetState(clamped);
					++gun_depth_clamped;
				}
			}
			~depth_clamp_scope()
			{
				if (c_)
				{
					c_->RSSetState(old_.Get());
				}
			}
			depth_clamp_scope(const depth_clamp_scope&) = delete;
			depth_clamp_scope& operator=(const depth_clamp_scope&) = delete;

		private:
			static ID3D11RasterizerState* clamped_for(ID3D11DeviceContext* c, ID3D11RasterizerState* original)
			{
				for (const auto& r : clamp.rasters)
				{
					if (r.clamped && r.original == original)
					{
						return r.clamped.Get();
					}
				}
				D3D11_RASTERIZER_DESC desc{ D3D11_FILL_SOLID, D3D11_CULL_BACK, FALSE, 0, 0.0f, 0.0f, TRUE, FALSE, FALSE, FALSE };
				if (original)
				{
					original->GetDesc(&desc);
				}
				if (!desc.DepthClipEnable)
				{
					return nullptr;
				}
				desc.DepthClipEnable = FALSE;
				ComPtr<ID3D11Device> device;
				c->GetDevice(&device);
				auto& slot = clamp.rasters[clamp.next];
				ComPtr<ID3D11RasterizerState> made;
				if (!device || FAILED(device->CreateRasterizerState(&desc, &made)))
				{
					return nullptr;
				}
				// The game's state stays alive while it is bound: keyed by its pointer, a freed and reused one is only
				// mistaken for another of the same kind of draw.
				slot.original = original;
				slot.clamped = made;
				clamp.next = (clamp.next + 1) % static_cast<int>(sizeof(clamp.rasters) / sizeof(clamp.rasters[0]));
				return slot.clamped.Get();
			}
			ID3D11DeviceContext* c_{};
			ComPtr<ID3D11RasterizerState> old_;
		};

		void STDMETHODCALLTYPE draw_indexed_detour(ID3D11DeviceContext* c, UINT count, UINT start, INT base)
		{
			if (skip_draw(c) || scope_census_draw(c, count))
			{
				return;
			}
			check_eye1_leak(c);
			eye_census_draw(c);
			const depth_clamp_scope near_kept(c);
			if (probing.load(std::memory_order_relaxed) && probe_bindings.size() < 20000)
			{
				probe_bindings.push_back({ 'D', count, nullptr, 0, 0 });
			}
			dump_draw_state(c, count, start);
			if (muzzle_quads::draw(c, count, start, base, original_draw_indexed))
			{
				extra_mesh::after_draw(c, count, start, base, 1);
				return;
			}
			if (reticle_capture_draw(c, count, start, base))
			{
				return;
			}
			if (grab_state.load(std::memory_order_relaxed) == 1 && in_eye_render && !scope_rendering && !patching && grab_selected(c, count, start))
			{
				grab_reticle(c, count, start, base);
			}
			if (reticle_draw(c, count))
			{
				++reticle_draws;
				if (!patching && grab_count.load(std::memory_order_relaxed) == 0 && grab_state.load(std::memory_order_relaxed) == 1)
				{
					grab_reticle(c, count, start, base);
				}
				if (sight_lens_on.load(std::memory_order_relaxed) && draw_reticle_lens(c, count, start, base))
				{
					extra_mesh::after_draw(c, count, start, base, 1);
					return;
				}
				const bool forced = reticle_forced.load(std::memory_order_relaxed) != 0;
				const float tx = forced ? reticle_forced_tan[0].load(std::memory_order_relaxed) : reticle_tan[0].load(std::memory_order_relaxed);
				const float ty = forced ? reticle_forced_tan[1].load(std::memory_order_relaxed) : reticle_tan[1].load(std::memory_order_relaxed);
				if ((forced || reticle_valid.load(std::memory_order_relaxed)) && projection_sx > 0.0f && projection_sy > 0.0f && std::fabs(tx) < 1.5f && std::fabs(ty) < 1.5f
					&& draw_reticle_anchored(c, count, start, base, tx, ty))
				{
					++reticle_moved;
					extra_mesh::after_draw(c, count, start, base, 1);
					return;
				}
			}
			else if (count <= 64 && in_eye_render && !scope_rendering && glass_lens_draw(c) && draw_reticle_lens(c, count, start, base, false))
			{
				extra_mesh::after_draw(c, count, start, base, 1);
				return;
			}
			original_draw_indexed(c, count, start, base);
			note_exposure_draw(c);
			extra_mesh::after_draw(c, count, start, base, 1);
		}


		void STDMETHODCALLTYPE draw_indexed_instanced_detour(ID3D11DeviceContext* c, UINT count, UINT instances, UINT start, INT base, UINT first)
		{
			if (skip_draw(c) || scope_census_draw(c, count * instances))
			{
				return;
			}
			check_eye1_leak(c);
			eye_census_draw(c);
			if (probing.load(std::memory_order_relaxed) && probe_bindings.size() < 20000)
			{
				probe_bindings.push_back({ 'D', count, nullptr, 0, instances });
			}
			const depth_clamp_scope near_kept(c);
			muzzle_quads::note_instanced(c, count, instances, first);
			original_draw_indexed_instanced(c, count, instances, start, base, first);
			extra_mesh::after_draw(c, count, start, base, instances);
		}

		void STDMETHODCALLTYPE vs_set_constant_buffers1_detour(ID3D11DeviceContext* c, UINT s, UINT n, ID3D11Buffer* const* b, const UINT* f, const UINT* k)
		{
			record('V', s, n, b, f, k);
			extra_mesh::on_vs_bindings(s, n, b, f, k);
			set_redirected<&original_vs_set_constant_buffers1, 'V'>(c, s, n, b, f, k);
		}

		void STDMETHODCALLTYPE ps_set_constant_buffers1_detour(ID3D11DeviceContext* c, UINT s, UINT n, ID3D11Buffer* const* b, const UINT* f, const UINT* k)
		{
			record('P', s, n, b, f, k);
			extra_mesh::on_ps_bindings(s, n, b, f, k);
			set_redirected<&original_ps_set_constant_buffers1, 'P'>(c, s, n, b, f, k);
		}

		void STDMETHODCALLTYPE cs_set_constant_buffers1_detour(ID3D11DeviceContext* c, UINT s, UINT n, ID3D11Buffer* const* b, const UINT* f, const UINT* k)
		{
			record('C', s, n, b, f, k);
			set_redirected<&original_cs_set_constant_buffers1, 'C'>(c, s, n, b, f, k);
		}

		// Render thread: the immediate context is only known once a frame has been presented.
		void hook_bindings(ID3D11Device* device)
		{
			binding_hooks_tried = true;
			ComPtr<ID3D11DeviceContext> context;
			device->GetImmediateContext(&context);
			ComPtr<ID3D11DeviceContext1> context1;
			if (FAILED(context.As(&context1)))
			{
				log::write("eye pass: no ID3D11DeviceContext1; binding hooks not installed");
				return;
			}
			void** const vtable = *reinterpret_cast<void***>(context1.Get());
			const struct { int slot; void* detour; void** original; } table[] = {
				{ vs_set_constant_buffers1_slot, &vs_set_constant_buffers1_detour, reinterpret_cast<void**>(&original_vs_set_constant_buffers1) },
				{ ps_set_constant_buffers1_slot, &ps_set_constant_buffers1_detour, reinterpret_cast<void**>(&original_ps_set_constant_buffers1) },
				{ cs_set_constant_buffers1_slot, &cs_set_constant_buffers1_detour, reinterpret_cast<void**>(&original_cs_set_constant_buffers1) },
				{ map_slot, &map_detour, reinterpret_cast<void**>(&original_map) },
				{ vs_set_constant_buffers_slot, &vs_set_constant_buffers_detour, reinterpret_cast<void**>(&original_vs_set_constant_buffers) },
				{ ps_set_constant_buffers_slot, &ps_set_constant_buffers_detour, reinterpret_cast<void**>(&original_ps_set_constant_buffers) },
				{ draw_indexed_slot, &draw_indexed_detour, reinterpret_cast<void**>(&original_draw_indexed) },
				{ draw_indexed_instanced_slot, &draw_indexed_instanced_detour, reinterpret_cast<void**>(&original_draw_indexed_instanced) },
				{ draw_slot, &draw_detour, reinterpret_cast<void**>(&original_draw) },
				{ draw_instanced_slot, &draw_instanced_detour, reinterpret_cast<void**>(&original_draw_instanced) },
				{ draw_indexed_instanced_indirect_slot, &draw_indexed_instanced_indirect_detour, reinterpret_cast<void**>(&original_draw_indexed_instanced_indirect) },
				{ draw_instanced_indirect_slot, &draw_instanced_indirect_detour, reinterpret_cast<void**>(&original_draw_instanced_indirect) },
			};
			for (const auto& entry : table)
			{
				MH_STATUS status = MH_CreateHook(vtable[entry.slot], entry.detour, entry.original);
				if (status == MH_OK)
				{
					status = MH_EnableHook(vtable[entry.slot]);
				}
				log::write("eye pass: binding hook slot %d: %s", entry.slot, MH_StatusToString(status));
			}
			extra_mesh::set_entry_points(original_draw_indexed, original_vs_set_constant_buffers1, original_ps_set_constant_buffers1, &read_arena_block);
			D3D11_BUFFER_DESC desc{};
			desc.ByteWidth = eye_buffer_size;
			desc.Usage = D3D11_USAGE_DYNAMIC;
			desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			if (FAILED(device->CreateBuffer(&desc, nullptr, &eye_buffer)))
			{
				log::write("eye pass: eye constant buffer creation failed");
			}
			eye_context = context;
			// Headset 2026-12-04: made at the first magnified raise, the scope's hooks (each MinHook enable suspends every
			// thread: 157 ms for the five) and shaders froze the game and the view flickered; made here, with the pass.
			install_scope_scissor(context.Get());
			prepare_scope_compose(device);
			std::vector<std::uint8_t> zeros(65536);
			D3D11_BUFFER_DESC poison_desc{};
			poison_desc.ByteWidth = 65536;
			poison_desc.Usage = D3D11_USAGE_IMMUTABLE;
			poison_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			D3D11_SUBRESOURCE_DATA poison_data{ zeros.data() };
			device->CreateBuffer(&poison_desc, &poison_data, &poison_buffer);
		}

		std::string write_file(const std::string& path, const void* data, std::size_t size)
		{
			std::ofstream file(path, std::ios::binary);
			file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
			return file ? std::string() : "cannot write " + path;
		}

		// Render thread, after the first eye: bindings as text, each bound buffer read back, the slot.
		std::string write_probe(ID3D11Device* device, const std::uint8_t* slot)
		{
			ComPtr<ID3D11DeviceContext> context;
			device->GetImmediateContext(&context);
			std::ofstream text(probe_prefix + "-bindings.txt");
			std::vector<ID3D11Buffer*> buffers;
			for (const binding& b : probe_bindings)
			{
				char line[96];
				std::snprintf(line, sizeof(line), "%c %u %p 0x%x %u\n", b.stage, b.slot, static_cast<void*>(b.buffer), b.first * 16, b.count * 16);
				text << line;
				if (b.buffer && std::find(buffers.begin(), buffers.end(), b.buffer) == buffers.end())
				{
					buffers.push_back(b.buffer);
				}
			}
			std::string error;
			for (ID3D11Buffer* buffer : buffers)
			{
				D3D11_BUFFER_DESC desc{};
				buffer->GetDesc(&desc);
				desc.Usage = D3D11_USAGE_STAGING;
				desc.BindFlags = 0;
				desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
				desc.MiscFlags = 0;
				desc.StructureByteStride = 0;
				ComPtr<ID3D11Buffer> staging;
				D3D11_MAPPED_SUBRESOURCE mapped{};
				if (FAILED(device->CreateBuffer(&desc, nullptr, &staging)))
				{
					error = "staging buffer creation failed";
					continue;
				}
				context->CopyResource(staging.Get(), buffer);
				if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
				{
					error = "map failed";
					continue;
				}
				char name[64];
				std::snprintf(name, sizeof(name), "-buffer-%p.bin", static_cast<void*>(buffer));
				const std::string written = write_file(probe_prefix + name, mapped.pData, desc.ByteWidth);
				context->Unmap(staging.Get(), 0);
				if (!written.empty())
				{
					error = written;
				}
			}
			if (const std::string written = write_file(probe_prefix + "-slot.bin", slot, slot_size); !written.empty())
			{
				error = written;
			}
			return error.empty() ? "ok bindings=" + std::to_string(probe_bindings.size()) + " buffers=" + std::to_string(buffers.size()) : "error: " + error;
		}

		void shift_view(std::uint8_t* view, float metres)
		{
			const auto* right = reinterpret_cast<const float*>(view + transform);
			auto* position = reinterpret_cast<float*>(view + transform + 0x30);
			for (int axis = 0; axis < 3; ++axis)
			{
				position[axis] += right[axis] * metres;
			}
			*reinterpret_cast<std::uint32_t*>(view + dirty_flags) |= 0x7;
			view_update(view, 0xf);
		}

		void shift_slot(std::uint8_t* slot, float metres)
		{
			for (const std::size_t offset : slot_views)
			{
				shift_view(slot + offset, metres);
			}
			const std::uint32_t count = *reinterpret_cast<const std::uint32_t*>(slot + sub_view_count);
			for (std::uint32_t i = 0; i < count && i < 4; ++i)
			{
				for (const std::size_t offset : sub_views)
				{
					shift_view(slot + offset + i * sub_view_stride, metres);
				}
			}
		}

		// Zoom test: the slot's two RenderViews get vertical FOV fov (radians); fov 0 restores saved.
		void zoom_slot(std::uint8_t* slot, float fov, float (&saved)[2][2])
		{
			for (int v = 0; v < 2; ++v)
			{
				std::uint8_t* const view = slot + slot_views[v];
				auto* const fov_y = reinterpret_cast<float*>(view + view_fov_y);
				auto* const fov_x = reinterpret_cast<float*>(view + view_fov_x);
				if (fov > 0.0f)
				{
					saved[v][0] = *fov_y;
					saved[v][1] = *fov_x;
					const float aspect = *reinterpret_cast<const float*>(view + view_aspect);
					*fov_y = fov;
					*fov_x = 2.0f * std::atan(std::tan(0.5f * fov) * aspect);
				}
				else
				{
					*fov_y = saved[v][0];
					*fov_x = saved[v][1];
				}
				*reinterpret_cast<std::uint32_t*>(view + dirty_flags) |= 0xf;
				view_update(view, 0xf);
			}
		}

		// Render thread, after the first eye's tonemap into the back buffer.
		void copy_eye(ComPtr<ID3D11Texture2D>& target)
		{
			ID3D11Resource* const source = back_buffer.load();
			if (!source)
			{
				return;
			}
			ComPtr<ID3D11Texture2D> texture;
			if (FAILED(source->QueryInterface(IID_PPV_ARGS(&texture))))
			{
				return;
			}
			ComPtr<ID3D11Device> device;
			texture->GetDevice(&device);
			D3D11_TEXTURE2D_DESC desc{};
			texture->GetDesc(&desc);
			const std::lock_guard guard(image_lock);
			D3D11_TEXTURE2D_DESC existing{};
			if (target)
			{
				target->GetDesc(&existing);
			}
			if (!target || existing.Width != desc.Width || existing.Height != desc.Height || existing.Format != desc.Format)
			{
				desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
				desc.MiscFlags = 0;
				desc.CPUAccessFlags = 0;
				desc.Usage = D3D11_USAGE_DEFAULT;
				target.Reset();
				if (FAILED(device->CreateTexture2D(&desc, nullptr, &target)))
				{
					return;
				}
			}
			ComPtr<ID3D11DeviceContext> context;
			device->GetImmediateContext(&context);
			context->CopyResource(target.Get(), source);
		}

		// The scope's constant patching runs on a worker while the second eye renders: the first eye's
		// blocks are read back and mapped by then, and the scope camera is built on copies of the
		// RenderViews, so the render thread only uploads the result afterwards.
		alignas(16) std::uint8_t scope_views[2][0x4e0];
		constant_patch scope_patch;
		std::vector<std::uint8_t> scope_upload;
		std::vector<std::pair<std::uint64_t, UINT>> scope_results; // block key -> first constant, ~0u = unchanged
		UINT scope_used{};
		HANDLE scope_start{};
		HANDLE scope_done{};
		bool scope_job_running{}; // render thread

		double microseconds(const LARGE_INTEGER& a, const LARGE_INTEGER& b)
		{
			LARGE_INTEGER frequency{};
			QueryPerformanceFrequency(&frequency);
			return 1e6 * static_cast<double>(b.QuadPart - a.QuadPart) / static_cast<double>(frequency.QuadPart);
		}

		void scope_job()
		{
			LARGE_INTEGER start{}, end{};
			QueryPerformanceCounter(&start);
			scope_upload.resize(eye_buffer_size);
			scope_results.clear();
			std::unordered_map<std::uint64_t, UINT> seen;
			UINT used = 0;
			for (const used_block& b : first_eye_blocks)
			{
				if (!b.buffer || b.count == 0 || b.count > 4096)
				{
					continue;
				}
				const std::uint64_t key = block_key(b.buffer, b.first);
				if (!seen.emplace(key, 0u).second)
				{
					continue;
				}
				const UINT aligned = (b.count * 16 + 255) & ~255u;
				UINT result = ~0u;
				float* const block = reinterpret_cast<float*>(scope_upload.data() + used);
				if (used + aligned > eye_buffer_size)
				{
					++eye_buffer_overflows;
				}
				else if (read_back(b.buffer, b.first, b.count, block) && patch_scope_block(scope_patch, block, b.count) > 0)
				{
					result = used / 16;
					used += aligned;
				}
				scope_results.emplace_back(key, result);
			}
			scope_used = used;
			QueryPerformanceCounter(&end);
			scope_prepare_us = static_cast<std::uint64_t>(microseconds(start, end));
		}

		DWORD WINAPI scope_worker(void*)
		{
			for (;;)
			{
				WaitForSingleObject(scope_start, INFINITE);
				scope_job();
				SetEvent(scope_done);
			}
		}

		// Before the second eye: the scope camera on copies of the first eye's RenderViews (centre), its
		// patch table, and the worker started. False when the scope cannot run this frame.
		bool start_scope_job(const scope_request& request, const float (&centre)[2][0x4e0 / 4])
		{
			if (!(request.render_fov_y > 0.0f && request.render_fov_y < 3.0f))
			{
				return false;
			}
			if (!scope_start)
			{
				scope_start = CreateEventW(nullptr, FALSE, FALSE, nullptr);
				scope_done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
				HANDLE thread = scope_start && scope_done ? CreateThread(nullptr, 0, scope_worker, nullptr, 0, nullptr) : nullptr;
				if (!thread)
				{
					log::write("eye pass: scope worker not started");
					return false;
				}
				CloseHandle(thread);
			}
			for (int v = 0; v < 2; ++v)
			{
				std::uint8_t* const view = scope_views[v];
				std::memcpy(view, centre[v], sizeof(scope_views[v]));
				float rows[16];
				std::memcpy(rows, view + transform, sizeof(rows));
				float moved[16];
				scope_math::compose_rows(rows, request.relative, moved);
				std::memcpy(view + transform, moved, sizeof(moved));
				const float aspect = *reinterpret_cast<const float*>(view + view_aspect);
				*reinterpret_cast<float*>(view + view_fov_y) = request.render_fov_y;
				*reinterpret_cast<float*>(view + view_fov_x) = 2.0f * std::atan(std::tan(0.5f * request.render_fov_y) * aspect);
				*reinterpret_cast<std::uint32_t*>(view + dirty_flags) |= 0xf;
				view_update(view, 0xf);
			}
			scope_y_scale = 1.0f / std::tan(0.5f * request.render_fov_y);
			scope_patch.clear();
			for (int v = 0; v < 2; ++v)
			{
				scope_patch.add_view(centre[v], reinterpret_cast<const float*>(scope_views[v]), 0x4e0 / 4);
			}
			scope_job_running = true;
			SetEvent(scope_start);
			return true;
		}

		// The worker must be done before the read-back arenas are unmapped.
		void finish_scope_job()
		{
			if (scope_job_running)
			{
				WaitForSingleObject(scope_done, INFINITE);
				scope_job_running = false;
			}
		}

		// Step 4 of the flicker brief (src/stereo/exposure_ring.hpp): the view's post state is [renderer + 0x88 + 8 * view index
		// (slot+0x5C8)] (48785 0x140CEAB29, the same bytes in 179547) and its luminance ring index is at +0x48 (the advance
		// 0x140BBCDAC, table entry luminance_ring_advance). Guarded reads: a wrong pointer ends the guard, not the game.
		std::atomic<bool> scope_exposure_guard_on{ true };
		std::uint64_t scope_exposure_guarded{}, scope_exposure_unguarded{};

		std::uint32_t* luminance_ring_index(void* renderer, const std::uint8_t* slot)
		{
			__try
			{
				const std::uint32_t view = *reinterpret_cast<const std::uint32_t*>(slot + 0x5c8);
				if (view > 8)
				{
					return nullptr;
				}
				auto* const post = *reinterpret_cast<std::uint8_t**>(static_cast<std::uint8_t*>(renderer) + 0x88 + 8 * view);
				if (!post)
				{
					return nullptr;
				}
				auto* const index = reinterpret_cast<std::uint32_t*>(post + 0x48);
				return *index < exposure_ring_slots ? index : nullptr;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				return nullptr;
			}
		}

		// Returns the index to put back (or -1: nothing changed).
		int begin_scope_exposure_guard(void* renderer, const std::uint8_t* slot)
		{
			if (!scope_exposure_guard_on.load(std::memory_order_relaxed) || !::bfvr::game::at(0x140BBCDAC))
			{
				++scope_exposure_unguarded;
				return -1;
			}
			std::uint32_t* const index = luminance_ring_index(renderer, slot);
			if (!index)
			{
				++scope_exposure_unguarded;
				return -1;
			}
			const int kept = static_cast<int>(*index);
			*index = static_cast<std::uint32_t>(scope_luminance_slot(kept));
			++scope_exposure_guarded;
			return kept;
		}

		void end_scope_exposure_guard(void* renderer, const std::uint8_t* slot, int kept)
		{
			if (kept < 0)
			{
				return;
			}
			if (std::uint32_t* const index = luminance_ring_index(renderer, slot))
			{
				*index = static_cast<std::uint32_t>(kept);
			}
		}

		// After the second eye: the slot's RenderViews take the scope camera, the worker's blocks are
		// uploaded, the world is rendered once more, the lens is cut out of the back buffer, and the back
		// buffer and slot are put back.
		void render_scope(void* renderer, std::uint8_t* slot, void* context, const scope_request& request)
		{
			LARGE_INTEGER start{}, waited{}, rendered{}, composed_at{};
			QueryPerformanceCounter(&start);
			finish_scope_job();
			QueryPerformanceCounter(&waited);
			ID3D11Resource* const buffer = back_buffer.load();
			ComPtr<ID3D11Texture2D> texture;
			if (!buffer || FAILED(buffer->QueryInterface(IID_PPV_ARGS(&texture))))
			{
				return;
			}
			alignas(16) static std::uint8_t saved[2][0x4e0];
			for (int v = 0; v < 2; ++v)
			{
				std::memcpy(saved[v], slot + slot_views[v], sizeof(saved[v]));
				std::memcpy(slot + slot_views[v], scope_views[v], sizeof(scope_views[v]));
			}
			const float aspect = *reinterpret_cast<const float*>(slot + slot_views[0] + view_aspect);
			// Blocks the render thread writes during the scope render are patched with the scope's table.
			std::swap(patch, scope_patch);
			patched_blocks.clear();
			for (const auto& [key, result] : scope_results)
			{
				patched_blocks.emplace(key, result);
			}
			eye_offset = 0;
			eye_buffer_discarded = false;
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (scope_used && SUCCEEDED(original_map(eye_context.Get(), eye_buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
			{
				std::memcpy(mapped.pData, scope_upload.data(), scope_used);
				eye_context->Unmap(eye_buffer.Get(), 0);
				eye_buffer_discarded = true;
				eye_offset = scope_used;
			}
			// Only the lens circle is used: pixel work outside it (with a margin for blurs) is scissored away.
			const bool scissor = scope_scissor_on.load(std::memory_order_relaxed) && eye_context;
			if (scissor)
			{
				install_scope_scissor(eye_context.Get());
				D3D11_TEXTURE2D_DESC desc{};
				texture->GetDesc(&desc);
				constexpr float margin = 1.3f;
				begin_scope_scissor(eye_context.Get(), desc.Width, desc.Height, 0.5f * request.crop * margin / aspect, 0.5f * request.crop * margin);
			}
			scope_rendering = true;
			patching = true;
			extra_mesh::begin_render(2);
			const int ring_kept = begin_scope_exposure_guard(renderer, slot);
			exposure_probe::note_post_state(renderer, slot, 2, false);
			scope_census_begin();
			original_per_view_render(renderer, slot, context);
			scope_census_end();
			exposure_probe::note_post_state(renderer, slot, 2, true);
			end_scope_exposure_guard(renderer, slot, ring_kept);
			extra_mesh::end_render();
			patching = false;
			scope_rendering = false;
			if (scissor)
			{
				end_scope_scissor(eye_context.Get());
			}
			QueryPerformanceCounter(&rendered);

			ComPtr<ID3D11Device> device;
			texture->GetDevice(&device);
			ComPtr<ID3D11DeviceContext> immediate;
			device->GetImmediateContext(&immediate);
			compose_scope(immediate.Get(), texture.Get(), aspect, request);
			{
				// The monitor and the UI pass keep the second eye's image.
				const std::lock_guard guard(image_lock);
				if (image_second)
				{
					immediate->CopyResource(texture.Get(), image_second.Get());
				}
			}
			for (int v = 0; v < 2; ++v)
			{
				std::memcpy(slot + slot_views[v], saved[v], sizeof(saved[v]));
			}
			++scope_renders;
			QueryPerformanceCounter(&composed_at);
			scope_wait_us = static_cast<std::uint64_t>(microseconds(start, waited));
			scope_render_us = static_cast<std::uint64_t>(microseconds(waited, rendered));
			scope_compose_us = static_cast<std::uint64_t>(microseconds(rendered, composed_at));
			scope_ms = static_cast<float>(microseconds(start, composed_at) / 1000.0);
		}

		// Fixed foveated rendering for one eye's render, sized to the back buffer.
		void begin_eye_foveation()
		{
			ID3D11Resource* const buffer = back_buffer.load();
			ComPtr<ID3D11Texture2D> texture;
			if (!eye_context || !buffer || FAILED(buffer->QueryInterface(IID_PPV_ARGS(&texture))))
			{
				return;
			}
			D3D11_TEXTURE2D_DESC desc{};
			texture->GetDesc(&desc);
			begin_foveation(eye_context.Get(), desc.Width, desc.Height);
		}

		void __fastcall per_view_render_detour(void* renderer, std::uint8_t* slot, void* context)
		{
			const int flags = mode.load(std::memory_order_relaxed);
			if (!(flags & 1) || !slot || safety::mod_disabled() || !safety::campaign_level_loaded())
			{
				original_per_view_render(renderer, slot, context);
				return;
			}
			if (!binding_hooks_tried)
			{
				if (ID3D11Resource* const buffer = back_buffer.load())
				{
					ComPtr<ID3D11Device> device;
					buffer->GetDevice(&device);
					hook_bindings(device.Get());
				}
			}
			const std::uint64_t frame = ++frames;
			exposure_probe::frame_begin();
			const std::uint64_t abandoned_before = pair.abandoned();
			pair.begin(frame);
			abandoned += pair.abandoned() - abandoned_before;

			const bool patch_constants = (flags & 8) != 0 && eye_buffer && original_map;
			const bool shifted_last = (flags & 2) != 0 || patch_constants;
			const bool restore = (flags & 4) != 0;
			const float metres = shift.load(std::memory_order_relaxed);
			if (restore)
			{
				if (!snapshot)
				{
					snapshot = std::make_unique<std::uint8_t[]>(slot_size);
				}
				std::memcpy(snapshot.get(), slot, slot_size);
			}

			// First eye: the shifted one unless it should end up on screen.
			if (!shifted_last)
			{
				shift_slot(slot, metres);
			}
			const bool probe = probe_requested.exchange(false);
			if (probe)
			{
				probe_bindings.clear();
				probing = true;
			}
			if (patch_constants)
			{
				first_eye_blocks.clear();
				collecting = true;
				begin_readback();
				ComPtr<ID3D11Device> device;
				eye_context->GetDevice(&device);
				gpu_begin(device.Get(), eye_context.Get());
				gpu_stamp(0);
				begin_eye_foveation();
			}
			extra_mesh::begin_render(0);
			{
				const std::lock_guard guard(plain_lock);
				plain_draws.clear();
			}
			begin_state_dump();
			reset_eye_discards();
			glass_eye = 0;
			++leak_render_index;
			grab_matches = 0;
			reset_glass_arts(0);
			reticle_capture_begin_eye(0);
			in_eye_render = true;
			muzzle_quads::begin_pass();
			frame_memory::mark(frame_memory::stage::eye1_start);
			exposure_probe::note_post_state(renderer, slot, 0, false);
			original_per_view_render(renderer, slot, context);
			exposure_probe::note_post_state(renderer, slot, 0, true);
			frame_memory::mark(frame_memory::stage::eye1_end);
			muzzle_quads::end_pass();
			in_eye_render = false;
			end_state_dump();
			{
				const std::lock_guard guard(plain_lock);
				plain_draws_last = plain_draws;
			}
			extra_mesh::end_render();
			if (patch_constants)
			{
				end_foveation(eye_context.Get());
				gpu_stamp(1);
			}
			collecting = false;
			probing = false;
			pair.rendered(0, frame);
			draw_lens_picture(eye_context.Get(), 0);
			copy_eye(image);
			if (probe)
			{
				ID3D11Resource* const buffer = back_buffer.load();
				ComPtr<ID3D11Device> device;
				if (buffer)
				{
					buffer->GetDevice(&device);
				}
				probe_result = device ? write_probe(device.Get(), slot) : "error: no device yet";
				SetEvent(probe_done);
			}

			if (restore)
			{
				std::memcpy(slot, snapshot.get(), slot_size);
			}
			else if (!shifted_last)
			{
				shift_slot(slot, -metres);
			}
			// Eye-2 constants: every RenderView window that changes with the move (constant_patch).
			alignas(16) static float centre_views[2][0x4e0 / 4];
			if (patch_constants)
			{
				for (int v = 0; v < 2; ++v)
				{
					std::memcpy(centre_views[v], slot + slot_views[v], sizeof(centre_views[v]));
				}
			}
			const float zoom_fov = patch_constants ? zoom_test_fov.load(std::memory_order_relaxed) : 0.0f;
			zoom_active = zoom_fov > 0.0f;
			scope_request scope;
			bool scope_this_frame = false;
			float zoom_saved[2][2]{};
			if (zoom_active)
			{
				zoom_slot(slot, zoom_fov, zoom_saved);
			}
			else if (shifted_last)
			{
				shift_slot(slot, metres);
			}
			if (patch_constants)
			{
				patch.clear();
				for (int v = 0; v < 2; ++v)
				{
					patch.add_view(centre_views[v], reinterpret_cast<const float*>(slot + slot_views[v]), 0x4e0 / 4);
				}
				patch_windows = static_cast<unsigned>(patch.matrices() + patch.positions());
				projection_sx = centre_views[0][0x320 / 4];
				{
					const std::lock_guard guard(projection_lock);
					std::memcpy(world_projection_copy, centre_views[0] + 0x320 / 4, sizeof(world_projection_copy));
					world_projection_valid = true;
				}
				projection_sy = centre_views[0][0x320 / 4 + 5];
				patched_blocks.clear();
				late_failed_keys.clear();
				frame_fg_valid = false;
				frame_foreground_y = 0.0f;
				eye_offset = 0;
				eye_buffer_discarded = false;
				eye2_draws = 0;
				LARGE_INTEGER read_start{}, read_end{}, read_frequency{};
				QueryPerformanceCounter(&read_start);
				map_readbacks();
				if (!zoom_active)
				{
					scope = latest_scope_request();
					scope_this_frame = scope.active && GetTickCount64() - scope.at < 250 && start_scope_job(scope, centre_views);
				}
				prepare_eye_blocks();
				QueryPerformanceCounter(&read_end);
				QueryPerformanceFrequency(&read_frequency);
				readback_ms = static_cast<float>(1000.0 * static_cast<double>(read_end.QuadPart - read_start.QuadPart) / static_cast<double>(read_frequency.QuadPart));
				patching = true;
			}

			const bool probe_second = probe_second_requested.exchange(false);
			if (probe_second)
			{
				probe_bindings.clear();
				probing = true;
			}
			LARGE_INTEGER start{}, end{}, frequency{};
			QueryPerformanceCounter(&start);
			if (patch_constants)
			{
				begin_eye_foveation();
			}
			extra_mesh::begin_render(1);
			reset_eye_discards();
			glass_eye = 1;
			reset_glass_arts(1);
			reticle_capture_begin_eye(1);
			in_eye_render = true;
			muzzle_quads::begin_pass();
			exposure_probe::note_post_state(renderer, slot, 1, false);
			original_per_view_render(renderer, slot, context);
			exposure_probe::note_post_state(renderer, slot, 1, true);
			if (eye_census_renders.load() > 0)
			{
				eye_census_render_end();
				++eye_census_render;
				--eye_census_renders;
			}
			frame_memory::mark(frame_memory::stage::eye2_end);
			muzzle_quads::end_pass();
			in_eye_render = false;
			extra_mesh::end_render();
			if (patch_constants)
			{
				end_foveation(eye_context.Get());
			}
			patching = false;
			if (frame_foreground_y > 0.0f)
			{
				foreground_y_scale = frame_foreground_y;
				foreground_y_at = GetTickCount64();
				frame_foreground_y = 0.0f;
			}
			probing = false;
			draw_lens_picture(eye_context.Get(), 1);
			copy_eye(image_second);
			if (probe_second)
			{
				ID3D11Resource* const buffer = back_buffer.load();
				ComPtr<ID3D11Device> device;
				if (buffer)
				{
					buffer->GetDevice(&device);
				}
				probe_result = device ? write_probe(device.Get(), slot) : "error: no device yet";
				SetEvent(probe_done);
			}
			QueryPerformanceCounter(&end);
			QueryPerformanceFrequency(&frequency);
			extra_ms = static_cast<float>(1000.0 * static_cast<double>(end.QuadPart - start.QuadPart) / static_cast<double>(frequency.QuadPart));
			if (patch_constants)
			{
				gpu_stamp(2);
			}
			if (scope_this_frame)
			{
				render_scope(renderer, slot, context, scope);
				frame_memory::mark(frame_memory::stage::scope_end);
				gpu_stamp(3);
				gpu_ring[gpu_index].scope = true;
			}
			if (patch_constants)
			{
				gpu_end();
				finish_scope_job();
				end_readback();
				if (zoom_active)
				{
					zoom_slot(slot, 0.0f, zoom_saved);
				}
				else
				{
					shift_slot(slot, -metres);
				}
			}
			zoom_active = false;
			if (eye_context)
			{
				exposure_probe::frame_end(eye_context.Get());
			}

			const std::uint64_t rejected_before = pair.rejected();
			pair.rendered(1, frame);
			rejected += pair.rejected() - rejected_before;
			if (pair.complete())
			{
				++pairs;
			}
		}

		bool matches(std::uint64_t address, const std::uint8_t* expected, std::size_t size)
		{
			std::uint8_t bytes[32]{};
			return size <= sizeof(bytes)
				&& ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(static_cast<std::uintptr_t>(address)), bytes, size, nullptr)
				&& std::memcmp(bytes, expected, size) == 0;
		}

		std::string install()
		{
#if defined(_M_X64)
			static bool installed = false;
			if (installed)
			{
				return {};
			}
			if (!matches(per_view_render_address(), per_view_render_prologue, sizeof(per_view_render_prologue))
				|| !matches(view_update_address(), view_update_prologue, sizeof(view_update_prologue)))
			{
				return "error: per-view render or view update does not match build 179547";
			}
			view_update = reinterpret_cast<view_update_t>(static_cast<std::uintptr_t>(view_update_address()));
			auto* const target = reinterpret_cast<void*>(static_cast<std::uintptr_t>(per_view_render_address()));
			MH_STATUS status = MH_CreateHook(target, reinterpret_cast<void*>(&per_view_render_detour), reinterpret_cast<void**>(&original_per_view_render));
			if (status == MH_OK)
			{
				status = MH_EnableHook(target);
			}
			log::write("eye pass: hook on %p: %s", target, MH_StatusToString(status));
			if (status != MH_OK)
			{
				return std::string("error: ") + MH_StatusToString(status);
			}
			installed = true;
			return {};
#else
			return "error: x64 only";
#endif
		}
	}

	std::string set_eye_pass(int new_mode, float shift_m)
	{
		if (const std::string error = install(); !error.empty())
		{
			return error;
		}
		if (new_mode >= 0)
		{
			shift = shift_m;
			mode = new_mode & 47;
			view_projection_rule = (new_mode & 32) != 0;
			eye_shift_metres = shift_m;
		}
		std::string text = "eyepass mode=" + std::to_string(mode.load()) + " shift=" + std::to_string(shift.load()) + " " + eye_pass_report();
		// Racy read of render-thread counters: research output only.
		for (int i = 0; i < category_count; ++i)
		{
			const category& c = categories[i];
			char line[96];
			std::snprintf(line, sizeof(line), "\n  %c slot %u %u bytes: scanned %llu patched %llu", c.stage, c.slot, c.bytes, c.scanned, c.patched);
			text += line;
		}
		return text;
	}

	std::string probe_eye_pass(const std::string& prefix, bool second_eye)
	{
		if (prefix.empty())
		{
			return "error: usage: eyeprobe <path prefix>";
		}
		if (!(mode.load() & 1))
		{
			return "error: eyepass is off";
		}
		probe_prefix = prefix;
		probe_result.clear();
		probe_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		(second_eye ? probe_second_requested : probe_requested) = true;
		const DWORD waited = WaitForSingleObject(probe_done, 5000);
		probe_requested = false;
		probe_second_requested = false;
		CloseHandle(probe_done);
		probe_done = nullptr;
		return waited == WAIT_OBJECT_0 ? probe_result : "error: no eye-pass frame within 5 s";
	}

	void set_eye_pass_shift(float metres)
	{
		if (std::isfinite(metres) && metres > 0.0f && metres < 0.2f)
		{
			shift = metres;
			eye_shift_metres = metres;
		}
	}

	std::string set_scope_scissor(int on)
	{
		if (on == 0 || on == 1)
		{
			scope_scissor_on = on == 1;
		}
		return std::string("scopescissor ") + (scope_scissor_on.load() ? "1 " : "0 ") + scope_scissor_report();
	}

	std::string set_eye_zoom(float degrees)
	{
		const bool on = std::isfinite(degrees) && degrees >= 1.0f && degrees <= 120.0f;
		zoom_test_fov = on ? degrees * 3.14159265f / 180.0f : 0.0f;
		return on ? "eyezoom " + std::to_string(degrees) + " deg (second eye; eyeshot2 to compare)" : "eyezoom off";
	}

	std::uint64_t eye_pass_pairs()
	{
		return pairs.load();
	}

	std::string set_eye_skip(UINT from, UINT to)
	{
		skip_to = 0;
		skip_from = from;
		skip_to = to;
		return "eyeskip " + std::to_string(from) + ".." + std::to_string(to) + " (last eye-2 draw count " + std::to_string(eye2_draws) + ")";
	}

	std::string set_arena_cap(int cap)
	{
		if (cap >= 1 && cap <= max_arenas)
		{
			arena_cap = cap;
			const std::lock_guard guard(arena_lock);
			arena_count = std::min(arena_count, cap);
		}
		int count = 0;
		{
			const std::lock_guard guard(arena_lock);
			count = arena_count;
		}
		return "eyearenas cap=" + std::to_string(arena_cap.load()) + " tracked=" + std::to_string(count) + " evictions="
			+ std::to_string(arena_evictions.load());
	}

	std::string set_discard_fix(int on)
	{
		if (on == 0 || on == 1)
		{
			discard_fix = on == 1;
		}
		return "eyefix discard_fix=" + std::to_string(discard_fix.load() ? 1 : 0) + " stale_after_discard=" + std::to_string(stale_after_discard.load());
	}

	void set_eye_late_readback(bool on)
	{
		late_readback = on;
	}

	std::string eye_census_command(const std::string& argument)
	{
		const int renders = argument.empty() ? 300 : std::clamp(std::atoi(argument.c_str()), 10, 5000);
		{
			const std::lock_guard guard(eye_census_lock);
			eye_census.clear();
		}
		census_slot2_missed = census_no_copy = census_bad_layout = census_world_layout = census_foreground = 0;
		census_fg_renders = census_fg_max = census_fg_this = 0;
		late32_no_cpu = late32_patch_failed = late32_ok = 0;
		fallback_current = fallback_other = fallback_unknown = fallback_other_soldier = 0;
		fallback_worst = fallback_worst_soldier = 0.0f;
		census_fg_late = census_fg_draw_valid = census_fg_draw_foreground = 0;
		census_after_checked = census_after_valid = census_after_foreground = 0;
		census_fg_blocks.clear();
		census_fg_discarded = census_fg_plain_ok = census_fg_plain_failed = census_fg_keyed_ok = census_fg_keyed_failed = census_fg_absent = 0;
		std::fill(std::begin(census_fg_render_hist), std::end(census_fg_render_hist), 0u);
		eye_census_renders = renders;
		const ULONGLONG start = GetTickCount64();
		while (eye_census_renders.load() > 0 && GetTickCount64() - start < 60000)
		{
			Sleep(50);
		}
		eye_census_renders = 0;
		Sleep(100);
		const std::lock_guard guard(eye_census_lock);
		for (outcome_entry& e : eye_census)
		{
			e.close();
		}
		std::vector<outcome_entry> sorted = eye_census;
		// The suspects first: pairs whose missed count changes from render to render.
		std::sort(sorted.begin(), sorted.end(), [](const outcome_entry& a, const outcome_entry& b) {
			const bool av = a.min_missed != a.max_missed, bv = b.min_missed != b.max_missed;
			return av != bv ? av : a.renders_missed > b.renders_missed;
		});
		std::string text = "eyecensus: second-eye renders " + std::to_string(renders) + "; per VS/PS pair: renders seen, draws per render min-max, draws with no redirected VS block per render min-max, renders with any\n";
		int lines = 0;
		for (const outcome_entry& e : sorted)
		{
			if (e.max_missed == 0 || lines >= 40)
			{
				continue;
			}
			++lines;
			char line[260];
			std::snprintf(line, sizeof(line), "%s vs %p ps %p renders %llu draws %u-%u missed %u-%u in %llu blocks %u %u %u %u\n",
				e.min_missed != e.max_missed ? "VARIES" : "steady", reinterpret_cast<void*>(e.vs), reinterpret_cast<void*>(e.ps), e.renders,
				e.min_draws, e.max_draws, e.min_missed, e.max_missed, e.renders_missed, e.sizes[0], e.sizes[1], e.sizes[2], e.sizes[3]);
			text += line;
		}
		char summary[400];
		std::snprintf(summary, sizeof(summary),
			"slot-2 512-byte blocks not redirected %llu: no first-eye copy %llu, not a per-view layout %llu, world camera %llu, first-person camera %llu\n"
			"renders with a first-person block left on the first eye's camera %llu of %d (most in one %llu; renders by count 0/1/2-4/5-16/17-64/more: %u %u %u %u %u %u)\n",
			census_slot2_missed, census_no_copy, census_bad_layout, census_world_layout, census_foreground, census_fg_renders, renders, census_fg_max,
			census_fg_render_hist[0], census_fg_render_hist[1], census_fg_render_hist[2], census_fg_render_hist[3], census_fg_render_hist[4], census_fg_render_hist[5]);
		text += summary;
		std::snprintf(summary, sizeof(summary),
			"first-person misses: arena discarded in this render %llu; plain key patched %llu / failed %llu; discard key patched %llu / failed %llu; in neither %llu\n",
			census_fg_discarded, census_fg_plain_ok, census_fg_plain_failed, census_fg_keyed_ok, census_fg_keyed_failed, census_fg_absent);
		text += summary;
		std::snprintf(summary, sizeof(summary), "first-person misses from a failed late block %llu; arena read again at the draw: a per-view layout %llu, first-person %llu\n",
			census_fg_late, census_fg_draw_valid, census_fg_draw_foreground);
		text += summary;
		std::snprintf(summary, sizeof(summary), "the same blocks read after the second eye's render: %llu, a per-view layout %llu, first-person %llu\n",
			census_after_checked, census_after_valid, census_after_foreground);
		text += summary;
		std::snprintf(summary, sizeof(summary), "first-person blocks from the read-back fallback: camera as the first eye's own %llu, another %llu (worst %.4f m; of them in soldier space %llu, worst %.4f m), no own block %llu\n",
			fallback_current, fallback_other, fallback_worst, fallback_other_soldier, fallback_worst_soldier, fallback_unknown);
		text += summary;
		std::snprintf(summary, sizeof(summary), "late 32-register blocks in the second eye: not readable %llu, patch failed %llu, patched %llu\n",
			late32_no_cpu, late32_patch_failed, late32_ok);
		text += summary;
		for (const outcome_entry& e : sorted)
		{
			if (e.fg_missed)
			{
				char line[200];
				std::snprintf(line, sizeof(line), "first-person missed: vs %p ps %p %llu draws\n", reinterpret_cast<void*>(e.vs), reinterpret_cast<void*>(e.ps), e.fg_missed);
				text += line;
			}
		}
		text += "pairs " + std::to_string(eye_census.size()) + "\n";
		return text;
	}

	std::string eye_leak_command(const std::string& argument)
	{
		const int seconds = argument.empty() ? 5 : std::clamp(std::atoi(argument.c_str()), 1, 60);
		{
			const std::lock_guard guard(leak_lock);
			leaks.clear();
		}
		const std::uint64_t renders_before = leak_render_index;
		leak_frames = leak_draws = leak_checked = 0;
		leak_watch = true;
		Sleep(static_cast<DWORD>(seconds * 1000));
		leak_watch = false;
		Sleep(100);
		std::string text = "eyeleak " + std::to_string(seconds) + " s: first-eye renders " + std::to_string(leak_render_index - renders_before) + ", with a draw reading the eye pass's buffer "
			+ std::to_string(leak_frames) + "; draws checked " + std::to_string(leak_checked) + ", leaking " + std::to_string(leak_draws) + "\n";
		const std::lock_guard guard(leak_lock);
		std::vector<leak_entry> sorted = leaks;
		std::sort(sorted.begin(), sorted.end(), [](const leak_entry& a, const leak_entry& b) { return a.draws > b.draws; });
		for (const leak_entry& e : sorted)
		{
			char line[160];
			std::snprintf(line, sizeof(line), "vs %p draws %llu slots vs=%x ps=%x\n", reinterpret_cast<void*>(e.shader), e.draws, e.stage_slots & 0xf, e.stage_slots >> 4);
			text += line;
		}
		return text;
	}

	std::string scope_census_command(const std::string& argument)
	{
		if (argument == "hide" || argument == "show")
		{
			census_hide = argument == "hide";
			return std::string("scopecensus hide=") + (census_hide.load() ? "1" : "0") + " hidden=" + std::to_string(census_hidden);
		}
		if (census_state.load() == 1 || census_state.load() == 2)
		{
			return "error: a census is running";
		}
		if (!census_done)
		{
			census_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		}
		ResetEvent(census_done);
		census_text.clear();
		census_state = 1;
		const DWORD waited = WaitForSingleObject(census_done, 5000);
		int expected = 1;
		census_state.compare_exchange_strong(expected, 0);
		if (waited != WAIT_OBJECT_0)
		{
			return "error: no scope render within 5 s (a magnified sight must be up)";
		}
		census_state = 0;
		return census_text;
	}

	std::string set_eye_hide(const std::string& shaders)
	{
		if (shaders == "list")
		{
			const std::lock_guard guard(plain_lock);
			std::string text = "non-indexed draws (pixel shader, vertices, draws): " + std::to_string(plain_draws_last.size());
			for (const plain_draw& d : plain_draws_last)
			{
				char line[64];
				std::snprintf(line, sizeof(line), "\n%016llX %u %u", static_cast<unsigned long long>(d.shader), d.vertices, d.draws);
				text += line;
			}
			return text;
		}
		if (shaders == "plain")
		{
			hide_plain = true;
			return "eyehide: every non-indexed draw";
		}
		if (shaders == "null")
		{
			hide_null = true;
			return "eyehide: every draw without a pixel shader";
		}
		hide_plain = false;
		hide_null = false;
		int given = 0;
		const char* cursor = shaders.c_str();
		while (shaders != "off" && given < hide_shader_count)
		{
			char* end = nullptr;
			const unsigned long long value = std::strtoull(cursor, &end, 16);
			if (end == cursor || value == 0)
			{
				break;
			}
			hide_shaders[given++] = static_cast<std::uintptr_t>(value);
			cursor = end;
		}
		for (int i = given; i < hide_shader_count; ++i)
		{
			hide_shaders[i] = 0;
		}
		return given > 0 ? "eyehide: " + std::to_string(given) + " pixel shaders" : "eyehide off";
	}

	std::string set_eye_poison(const std::string& spec)
	{
		char stage{};
		UINT slot{}, bytes{};
		if (spec == "off" || sscanf_s(spec.c_str(), "%c %u %u", &stage, 1u, &slot, &bytes) < 2)
		{
			poison_stage = 0;
			return "eyepoison off";
		}
		poison_slot = slot;
		poison_bytes = bytes;
		poison_stage = stage;
		return std::string("eyepoison ") + stage + " slot " + std::to_string(slot) + " bytes " + std::to_string(bytes);
	}

	float foreground_half_fov(float fallback)
	{
		const float y = foreground_y_scale.load(std::memory_order_relaxed);
		const std::uint64_t at = foreground_y_at.load(std::memory_order_relaxed);
		const std::uint64_t now = GetTickCount64();
		if ((now > at && now - at > 500) || !(y > 1.0f && y < 30.0f))
		{
			return fallback;
		}
		return std::atan(1.0f / y);
	}

	void set_reticle_view(bool valid, float tan_x, float tan_y)
	{
		reticle_tan[0] = tan_x;
		reticle_tan[1] = tan_y;
		reticle_valid = valid;
	}

	void set_lens_axes(bool valid, const float (&along)[3], const float (&up)[3])
	{
		const std::lock_guard guard(lens_axes_lock);
		lens_axes_valid = valid;
		std::memcpy(lens_along, along, sizeof(lens_along));
		std::memcpy(lens_up, up, sizeof(lens_up));
	}

	void set_optic_picture_tune(float right, float up, float forward, float size)
	{
		picture_tune_right = right;
		picture_tune_up = up;
		picture_tune_forward = forward;
		picture_tune_size = size > 0.05f ? size : 1.0f;
	}

	void set_scope_eye_box(float metres)
	{
		scope_eye_box_m = std::isfinite(metres) ? std::fmax(0.005f, std::fmin(0.05f, metres)) : glass_eye_box;
	}

	void set_eyepiece_glass(bool on)
	{
		eyepiece_glass_on = on;
	}

	void set_gun_depth_clamp(bool on)
	{
		gun_depth_clamp_on = on;
	}

	void set_scope_exposure_guard(bool on)
	{
		scope_exposure_guard_on = on;
	}

	void set_scope_reticle_capture(bool on)
	{
		reticle_capture_on = on;
	}

	std::string scope_capture_command(const std::string& argument)
	{
		if (argument == "clear")
		{
			capture_clear = true;
		}
		else if (argument == "hold 1" || argument == "hold 0")
		{
			capture_held = argument == "hold 1";
		}
		else if (!argument.empty())
		{
			return "usage: scopecapture [clear|hold 0|1]";
		}
		char text[200];
		std::snprintf(text, sizeof(text), "reticle_capture=%d card=%d step=%d held=%d this_kit=%d captured=%llu failed=%llu hidden=%llu", reticle_capture_on.load() ? 1 : 0,
			optic_zoom_card_now() ? 1 : 0, capture_step_seen.load(), capture_held.load() ? 1 : 0, cached_art_for(gun_kit_now()) ? 1 : 0,
			static_cast<unsigned long long>(captures_done.load()), static_cast<unsigned long long>(captures_failed.load()), static_cast<unsigned long long>(capture_hidden.load()));
		return text;
	}

	bool scope_glass_shown()
	{
		return GetTickCount64() - glass_shown_at.load(std::memory_order_relaxed) < 300;
	}

	std::string set_reticle_window(float radius, float rings)
	{
		reticle_window_override = radius;
		reticle_window_rings = rings;
		char text[160];
		std::snprintf(text, sizeof(text), "reticlewindow: radius %.4f (0 = the optic's own: %.4f), rings %.4f (glassdebug 3)", radius, optic_window_now(), rings);
		return text;
	}

	std::string set_glass_debug(int debug_mode)
	{
		glass_debug = debug_mode;
		return debug_mode == 1 ? "glassdebug: lens quads in colour (0 red, 1 green, 2 blue), sight line magenta"
			: debug_mode == 2 ? "glassdebug: the glass black, its reticle pure green"
			: debug_mode == 3 ? "glassdebug: the reticle lens quads magenta, their art green" : "glassdebug: off";
	}

	void set_sight_lens(bool on, float ads_fov_degrees, float brightness, float min_degrees)
	{
		sight_lens_on = on;
		sight_lens_fov = ads_fov_degrees;
		sight_lens_brightness = brightness;
		sight_lens_min_size = min_degrees;
	}

	void set_lens_eye(const pose& first_eye)
	{
		const std::lock_guard guard(lens_eye_lock);
		lens_eye = first_eye;
		lens_eye_valid = true;
	}

	bool scope_drawn_in_frame()
	{
		// #145 (headset 2026-11-24): the picture is only ever in the optic's own glass (or its disc at the eyepiece), in the
		// frame; the theater's quad showed it a second time as a disc 15 cm ahead of the eye (an OpenXR layer). #181: the
		// old in-frame lens path and the setting scope_glass are gone; the glass is the only way.
		return true;
	}

	std::string lens_report()
	{
		char text[1400];
		const std::lock_guard guard(lens_debug_lock);
		std::snprintf(text, sizeof(text),
			"reticle_span=%.4f level_fov=%.1f | glass_masks=%llu glass_composed=%llu glass_no_picture=%llu power=%.2f uv_per_tangent=%.3f line_uv=(%.3f %.3f) quads=%d glass_quad=%d areas=%llu/%llu/%llu on_line=%llu/%llu/%llu field=%.3f virtual=%llu projection_offset=(%.4f %.4f) | sight_lens=%d reticles=%llu art_size=%.4f fov=%.1f | lens_draws=%llu lens_skipped=%llu shift=%.4f extra=(%.4f %.4f) quad=(%.3f %.3f %.3f)\n"
			"  eye1 at (%.3f %.3f %.3f) lens in view (%.3f %.3f %.3f) ndc_x=%.3f\n  eye2 at (%.3f %.3f %.3f) lens in view (%.3f %.3f %.3f) ndc_x=%.3f",
			lens_span_seen.load(), optic_level_fov_now(), static_cast<unsigned long long>(glass_masks.load()), static_cast<unsigned long long>(glass_composed.load()),
			static_cast<unsigned long long>(glass_no_picture.load()), glass_power_seen.load(), glass_scale_seen.load(), glass_line_uv[0].load(), glass_line_uv[1].load(), glass_quads_seen.load(), glass_pick_seen.load(),
			static_cast<unsigned long long>(glass_area_seen[0].load()), static_cast<unsigned long long>(glass_area_seen[1].load()), static_cast<unsigned long long>(glass_area_seen[2].load()),
			static_cast<unsigned long long>(glass_on_line[0][0] + glass_on_line[1][0]), static_cast<unsigned long long>(glass_on_line[0][1] + glass_on_line[1][1]),
			static_cast<unsigned long long>(glass_on_line[0][2] + glass_on_line[1][2]), glass_field_seen.load(),
			static_cast<unsigned long long>(glass_fallbacks.load()), world_projection_copy[8], world_projection_copy[9],
			sight_lens_on.load() ? 1 : 0, static_cast<unsigned long long>(lens_reticles.load()), lens_size_seen.load(), sight_lens_fov.load(), static_cast<unsigned long long>(lens_draws.load()), static_cast<unsigned long long>(lens_skipped.load()),
			eye_shift_metres.load(), lens_extra_dx[0].load(), lens_extra_dx[1].load(), lens_debug_quad[0], lens_debug_quad[1], lens_debug_quad[2],
			lens_debug_eye[0][0], lens_debug_eye[0][1], lens_debug_eye[0][2], lens_debug_centre[0][0], lens_debug_centre[0][1], lens_debug_centre[0][2],
			lens_debug_centre[0][3], lens_debug_eye[1][0], lens_debug_eye[1][1], lens_debug_eye[1][2], lens_debug_centre[1][0], lens_debug_centre[1][1],
			lens_debug_centre[1][2], lens_debug_centre[1][3]);
		std::string report = text;
		char art_text[96];
		std::snprintf(art_text, sizeof(art_text), "\n  open_glass=%d magnifier=%d scope_arts=%llu quad_reads=%llu glass_arts=%d",
			optic_id_now() != 0 && optic_id_now() == open_glass_seen.load() ? 1 : 0, optic_is_magnifier_now() ? 1 : 0, static_cast<unsigned long long>(scope_arts_noted.load()),
			static_cast<unsigned long long>(scope_quad_reads.load()), glass_arts_seen.load());
		report += art_text;
		{
			char model_text[240];
			std::snprintf(model_text, sizeof(model_text), "\n  model eye=(%.4f %.4f behind %.4f) reach=%.4f light_on_line=%.3f dark=%llu remembered=0x%x exit=%d measured_eyepiece=%llu",
				glass_place_seen[0].load(), glass_place_seen[1].load(), glass_place_seen[2].load(), glass_reach_seen.load(), glass_field_seen.load(),
				static_cast<unsigned long long>(glass_dark.load()), glass_remembered_seen.load(), glass_exit_seen.load(),
				static_cast<unsigned long long>(eyepiece_from_finder.load()));
			report += model_text;
			char disc_text[256];
			std::snprintf(disc_text, sizeof(disc_text), "\n  gun_depth_clamp=%d clamped=%llu eyepiece_glass=%d discs=%llu disc_glass=%llu source=%d disc_exit=%d",
				gun_depth_clamp_on.load() ? 1 : 0, static_cast<unsigned long long>(gun_depth_clamped.load()), eyepiece_glass_on.load() ? 1 : 0, static_cast<unsigned long long>(eyepiece_discs.load()), static_cast<unsigned long long>(eyepiece_disc_glass.load()),
				eyepiece_disc_source.load(), eyepiece_disc_exit.load());
			report += disc_text;
			char tune_text[160];
			std::snprintf(tune_text, sizeof(tune_text), "\n  picture_tune right=%.1fcm up=%.1fcm forward=%.1fcm size=%.2f",
				100.0f * picture_tune_right.load(), 100.0f * picture_tune_up.load(), 100.0f * picture_tune_forward.load(), picture_tune_size.load());
			report += tune_text;
			int cached = 0;
			for (const cached_scope_art& entry : scope_art_cache)
			{
				cached += entry.view ? 1 : 0;
			}
			char capture_text[256];
			std::snprintf(capture_text, sizeof(capture_text), "\n  reticle_capture=%d card=%d step=%d cached=%d this_kit=%d captured=%llu failed=%llu hidden=%llu quads=%llu used=%llu",
				reticle_capture_on.load() ? 1 : 0, optic_zoom_card_now() ? 1 : 0, capture_step_seen.load(), cached, cached_art_for(gun_kit_now()) ? 1 : 0,
				static_cast<unsigned long long>(captures_done.load()), static_cast<unsigned long long>(captures_failed.load()), static_cast<unsigned long long>(capture_hidden.load()),
				static_cast<unsigned long long>(capture_quads.load()), static_cast<unsigned long long>(cached_arts_used.load()));
			report += capture_text;
			report += "\n  " + eyepiece_finder_report();
		}
		for (int k = 0; k < glass_max_arts && k < glass_arts_seen.load(); ++k)
		{
			std::snprintf(art_text, sizeof(art_text), " [span=%.4f aspect=%.2f anchor=(%.3f %.3f)]", glass_art_seen[k][0].load(), glass_art_seen[k][1].load(),
				glass_art_seen[k][2].load(), glass_art_seen[k][3].load());
			report += art_text;
		}
		{
			const std::lock_guard material_guard(material_seen_lock);
			for (int k = 0; k < 4; ++k)
			{
				report += "\n  material";
				report += material_context[k];
			}
		}
		return report;
	}

	std::string set_lens_fix(float dx1, float dx2)
	{
		lens_extra_dx[0] = dx1;
		lens_extra_dx[1] = dx2;
		return lens_report();
	}

	std::string reticle_command(const std::string& argument)
	{
		float tx = 0.0f, ty = 0.0f;
		if (argument.rfind("dump ", 0) == 0)
		{
			// One first-eye render's stencil-tested draws, written to the file.
			state_dump = 1;
			for (int waited = 0; waited < 40 && state_dump.load() != 3; ++waited)
			{
				Sleep(50);
			}
			const bool done = state_dump.exchange(0) == 3;
			const std::lock_guard guard(state_dump_lock);
			FILE* file{};
			if (!done || fopen_s(&file, argument.substr(5).c_str(), "w") != 0 || !file)
			{
				return done ? "reticle dump: cannot write the file" : "reticle dump: no eye render within 2 s";
			}
			for (const std::string& line : state_dump_lines)
			{
				std::fprintf(file, "%s\n", line.c_str());
			}
			std::fclose(file);
			return "reticle dump: " + std::to_string(state_dump_lines.size()) + " stencil-tested draws of " + std::to_string(state_dump_index) + " indexed draws";
		}
		if (argument.rfind("grab ", 0) == 0)
		{
			grab_folder = argument.substr(5);
			unsigned grab_c = 0, grab_s = 0, grab_d = 6, grab_n = 0;
			if (const std::size_t space = grab_folder.find(' '); space != std::string::npos
				&& sscanf_s(grab_folder.c_str() + space, "%u %u %u %u", &grab_c, &grab_s, &grab_d, &grab_n) >= 2)
			{
				grab_folder.resize(space);
			}
			grab_count = grab_c;
			grab_start = grab_s;
			grab_dest = grab_d;
			grab_nth = grab_n;
			CreateDirectoryA(grab_folder.c_str(), nullptr);
			grab_state = 1;
			for (int waited = 0; waited < 60 && grab_state.load() == 1; ++waited)
			{
				Sleep(50);
			}
			const int state = grab_state.exchange(0);
			return state == 2 ? grab_result : state == 3 ? "reticle grab: failed" : "reticle grab: no reticle quad drawn within 3 s (hold a sight to the eye)";
		}
		if (argument == "off")
		{
			reticle_forced = 0;
		}
		else if (sscanf_s(argument.c_str(), "%f %f", &tx, &ty) == 2)
		{
			reticle_forced_tan[0] = tx;
			reticle_forced_tan[1] = ty;
			reticle_forced = 1;
		}
		char text[256];
		std::snprintf(text, sizeof(text), "reticle valid=%d tan=(%.4f %.4f) forced=%d (%.4f %.4f) draws=%llu moved=%llu", reticle_valid.load() ? 1 : 0, reticle_tan[0].load(),
			reticle_tan[1].load(), reticle_forced.load(), reticle_forced_tan[0].load(), reticle_forced_tan[1].load(), reticle_draws.load(), reticle_moved.load());
		return text;
	}

	std::string eye_pass_report()
	{
		char text[1024];
		std::snprintf(text, sizeof(text), "eye_frames=%llu eye_pairs=%llu eye_rejected=%llu eye_abandoned=%llu eye_ms=%.2f eye_readback_ms=%.2f eye_windows=%u "
			"eye_redirected=%llu eye_blocks=%llu eye_overflows=%llu eye_late=%llu eye_late_patched=%llu eye_late_readback=%d/%llu eye_vp_shifted=%llu eye_view_blocks=%llu "
			"gpu_ms eye1=%.2f eye2=%.2f scope=%.2f scope_renders=%llu scope_hidden=%llu scope_ms=%.2f (worker %llu us, wait %llu us, render %llu us, compose %llu us) "
			"arena_discards eye1=%llu eye2=%llu stale_after_discard=%llu discard_fix=%d arena_evictions=%llu scope_exposure_guard=%d guarded=%llu unguarded=%llu",
			frames.load(), pairs.load(), rejected.load(), abandoned.load(), extra_ms.load(), readback_ms.load(), patch_windows.load(), bindings_redirected.load(),
			blocks_patched.load(), eye_buffer_overflows.load(), late_blocks.load(), late_patched.load(), late_readback.load() ? 1 : 0, late_from_readback.load(), view_projections_shifted.load(), per_view_blocks_shifted.load(),
			gpu_eye_ms[0].load(), gpu_eye_ms[1].load(), gpu_eye_ms[2].load(), scope_renders.load(), scope_hidden_blocks.load(), scope_ms.load(), scope_prepare_us.load(), scope_wait_us.load(), scope_render_us.load(), scope_compose_us.load(),
			arena_discards_eye1.load(), arena_discards_eye2.load(), stale_after_discard.load(), discard_fix.load() ? 1 : 0, arena_evictions.load(),
			scope_exposure_guard_on.load() ? 1 : 0, scope_exposure_guarded, scope_exposure_unguarded);
		return text;
	}

	void eye_pass_on_present(IDXGISwapChain* swap_chain)
	{
		ComPtr<ID3D11Resource> buffer;
		if (SUCCEEDED(swap_chain->GetBuffer(0, IID_PPV_ARGS(&buffer))))
		{
			// The swap chain keeps the buffer alive; the raw pointer is only compared and copied from.
			back_buffer = buffer.Get();
		}
	}

	ID3D11Texture2D* eye_pass_image(int eye)
	{
		const std::lock_guard guard(image_lock);
		return eye == 0 ? image.Get() : image_second.Get();
	}

	bool world_projection(float (&matrix)[16])
	{
		const std::lock_guard guard(projection_lock);
		std::memcpy(matrix, world_projection_copy, sizeof(matrix));
		return world_projection_valid;
	}
}
