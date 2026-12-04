#include "stereo/aim_depth.hpp"

#include <windows.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "body/arm_pose.hpp"
#include "common/log.hpp"
#include "input/vr_controls.hpp"
#include "stereo/aim_depth_math.hpp"
#include "stereo/camera_hook.hpp"
#include "stereo/eye_pass.hpp"
#include "stereo/tracking.hpp"

namespace bfvr::stereo
{
	using Microsoft::WRL::ComPtr;
	namespace math = aim_depth_math;

	namespace
	{
		std::mutex report_lock;
		D3D11_DEPTH_STENCIL_VIEW_DESC view_desc{};
		D3D11_TEXTURE2D_DESC texture_desc{};
		bool seen{};
		std::atomic<unsigned long long> frames{};
		std::atomic<bool> enabled{ true };

		// The depth at each sample's texel: one thread per sample (R24 of the R24G8 depth, 0..1).
		constexpr char shader_source[] = R"(
Texture2D<float> scene_depth : register(t0);
cbuffer samples : register(b0) { float4 texels[32]; };
RWBuffer<float> depths : register(u0);
[numthreads(32, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	float4 p = texels[id.x];
	depths[id.x] = p.z > 0.5 ? scene_depth.Load(int3(int(p.x), int(p.y), 0)) : -1.0;
}
)";
		struct gpu
		{
			ComPtr<ID3D11ComputeShader> shader;
			ComPtr<ID3D11Buffer> texels;  // constant buffer, 32 float4
			ComPtr<ID3D11Buffer> depths;  // 32 floats
			ComPtr<ID3D11UnorderedAccessView> depths_view;
			static constexpr int ring = 3;
			ComPtr<ID3D11Buffer> staging[ring];
			math::sample_set sets[ring];
			math::projection projections[ring];
			bool pending[ring]{};
			int next{};
			ComPtr<ID3D11ShaderResourceView> depth_view;
			ID3D11Resource* depth_view_of{};
			bool failed{};
		} g;

		// The optic grid (research): 128x128 texels round the sight line's point, one read, written to a file.
		constexpr int grid_side = 128;
		constexpr char grid_source[] = R"(
Texture2D<float> scene_depth : register(t0);
Texture2D<uint2> scene_stencil : register(t1);
cbuffer grid : register(b0) { float4 layout; }; // x0, y0 (texel of sample 0), step, -
RWBuffer<float> depths : register(u0);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	uint w, h;
	scene_depth.GetDimensions(w, h);
	int2 t = int2(layout.xy + float2(id.xy) * layout.z);
	bool inside = t.x >= 0 && t.y >= 0 && t.x < int(w) && t.y < int(h);
	depths[id.y * 128 + id.x] = inside ? scene_depth.Load(int3(t, 0)) : -1.0;
	depths[16384 + id.y * 128 + id.x] = inside ? float(scene_stencil.Load(int3(t, 0)).y) : -1.0;
}
)";
		struct grid_request
		{
			bool armed{};
			bool pending{};
			char path[260]{};
			float step{ 4.0f };
			bool from_eye{};     // read the right eye render's depth-stencil copy, not the HUD's
			bool eye_captured{};
			float x0{}, y0{};
			math::projection projection;
			pose eye;
			body::weapon_points points;
			unsigned long long written{};
			std::string last;
		};
		std::mutex grid_lock;
		grid_request grid_state;
		struct grid_gpu
		{
			ComPtr<ID3D11ComputeShader> shader;
			ComPtr<ID3D11Buffer> layout;
			ComPtr<ID3D11Buffer> depths;
			ComPtr<ID3D11UnorderedAccessView> depths_view;
			ComPtr<ID3D11Buffer> staging;
			ComPtr<ID3D11ShaderResourceView> stencil_view;
			ID3D11Resource* stencil_view_of{};
			ComPtr<ID3D11Texture2D> eye_copy;
			ComPtr<ID3D11ShaderResourceView> eye_depth_view;
			ComPtr<ID3D11ShaderResourceView> eye_stencil_view;
			bool failed{};
		} gg;

		void rotate_by(const float (&q)[4], const float (&v)[3], float (&out)[3])
		{
			const float x = q[0], y = q[1], z = q[2], w = q[3];
			const float tx = 2.0f * (y * v[2] - z * v[1]);
			const float ty = 2.0f * (z * v[0] - x * v[2]);
			const float tz = 2.0f * (x * v[1] - y * v[0]);
			out[0] = v[0] + w * tx + (y * tz - z * ty);
			out[1] = v[1] + w * ty + (z * tx - x * tz);
			out[2] = v[2] + w * tz + (x * ty - y * tx);
		}

		void rotate_into_eye(const float (&q)[4], const float (&v)[3], float (&out)[3])
		{
			const float conjugate[4]{ -q[0], -q[1], -q[2], q[3] };
			rotate_by(conjugate, v, out);
		}

		bool create_grid(ID3D11Device* device)
		{
			if (gg.shader)
			{
				return true;
			}
			if (gg.failed)
			{
				return false;
			}
			ComPtr<ID3DBlob> code, errors;
			if (FAILED(D3DCompile(grid_source, sizeof(grid_source) - 1, "optic_grid", nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
			{
				log::write("aim depth: optic grid shader failed: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
				gg.failed = true;
				return false;
			}
			D3D11_BUFFER_DESC cb{};
			cb.ByteWidth = 16;
			cb.Usage = D3D11_USAGE_DYNAMIC;
			cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			D3D11_BUFFER_DESC out{};
			out.ByteWidth = grid_side * grid_side * 8;
			out.Usage = D3D11_USAGE_DEFAULT;
			out.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
			D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
			uav.Format = DXGI_FORMAT_R32_FLOAT;
			uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
			uav.Buffer.NumElements = grid_side * grid_side * 2;
			D3D11_BUFFER_DESC staging{};
			staging.ByteWidth = out.ByteWidth;
			staging.Usage = D3D11_USAGE_STAGING;
			staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (!(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &gg.shader))
					&& SUCCEEDED(device->CreateBuffer(&cb, nullptr, &gg.layout)) && SUCCEEDED(device->CreateBuffer(&out, nullptr, &gg.depths))
					&& SUCCEEDED(device->CreateUnorderedAccessView(gg.depths.Get(), &uav, &gg.depths_view))
					&& SUCCEEDED(device->CreateBuffer(&staging, nullptr, &gg.staging))))
			{
				gg = grid_gpu{};
				gg.failed = true;
				return false;
			}
			return true;
		}

		// The sight line in OpenXR LOCAL: the game's eye point, along it, and the gun's right and up square to it.
		bool optic_frame(const body::weapon_points& points, float (&along)[3], float (&right)[3], float (&up)[3])
		{
			if (!points.has_sight || !points.has_root)
			{
				return false;
			}
			const float gun_up[3]{ 0.0f, 1.0f, 0.0f };
			float u[3]{};
			rotate_by(points.root_rotation, points.sight_direction, along);
			rotate_by(points.root_rotation, gun_up, u);
			float n = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
			if (n < 1e-6f)
			{
				return false;
			}
			for (float& c : along)
			{
				c /= n;
			}
			const float d = u[0] * along[0] + u[1] * along[1] + u[2] * along[2];
			for (int i = 0; i < 3; ++i)
			{
				up[i] = u[i] - along[i] * d;
			}
			n = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
			if (n < 1e-6f)
			{
				return false;
			}
			for (float& c : up)
			{
				c /= n;
			}
			// right = along x up (OpenXR LOCAL is right-handed: along -z, up +y gives right +x)
			right[0] = along[1] * up[2] - along[2] * up[1];
			right[1] = along[2] * up[0] - along[0] * up[2];
			right[2] = along[0] * up[1] - along[1] * up[0];
			return true;
		}

		void write_grid(const grid_request& request, const float* depths)
		{
			float along[3]{}, right[3]{}, up[3]{};
			const bool framed = optic_frame(request.points, along, right, up);
			FILE* file = nullptr;
			if (fopen_s(&file, request.path, "w") != 0 || !file)
			{
				grid_state.last = std::string("cannot write ") + request.path;
				return;
			}
			const pose& eye = request.eye;
			float eye_offset[3]{ eye.position[0] - request.points.sight_eye[0], eye.position[1] - request.points.sight_eye[1],
				eye.position[2] - request.points.sight_eye[2] };
			std::fprintf(file, "# optic grid: i j depth distance along right up stencil slope_right slope_up (metres, the optic frame from the game's eye point)\n");
			std::fprintf(file, "# framed=%d step=%.2f eye_in_frame=%.4f %.4f %.4f from_ads=%d\n", framed ? 1 : 0, request.step,
				eye_offset[0] * along[0] + eye_offset[1] * along[1] + eye_offset[2] * along[2],
				eye_offset[0] * right[0] + eye_offset[1] * right[1] + eye_offset[2] * right[2],
				eye_offset[0] * up[0] + eye_offset[1] * up[1] + eye_offset[2] * up[2], request.points.sight_from_ads ? 1 : 0);
			const float forward_eye[3]{ 0.0f, 0.0f, -1.0f };
			float forward[3]{};
			rotate_by(eye.orientation, forward_eye, forward);
			std::fprintf(file, "# eye=%.4f %.4f %.4f forward=%.4f %.4f %.4f sight_eye=%.4f %.4f %.4f along=%.4f %.4f %.4f up=%.4f %.4f %.4f x0=%.1f y0=%.1f\n",
				eye.position[0], eye.position[1], eye.position[2], forward[0], forward[1], forward[2], request.points.sight_eye[0],
				request.points.sight_eye[1], request.points.sight_eye[2], along[0], along[1], along[2], up[0], up[1], up[2], request.x0, request.y0);
			if (request.points.has_optic)
			{
				const float o[3]{ request.points.optic[0] - request.points.sight_eye[0], request.points.optic[1] - request.points.sight_eye[1],
					request.points.optic[2] - request.points.sight_eye[2] };
				std::fprintf(file, "# scope1_in_frame=%.4f %.4f %.4f\n", o[0] * along[0] + o[1] * along[1] + o[2] * along[2],
					o[0] * right[0] + o[1] * right[1] + o[2] * right[2], o[0] * up[0] + o[1] * up[1] + o[2] * up[2]);
			}
			const math::projection& p = request.projection;
			for (int j = 0; j < grid_side; ++j)
			{
				for (int i = 0; i < grid_side; ++i)
				{
					const float depth = depths[j * grid_side + i];
					const float distance = depth > 0.0f ? math::scene_distance(depth, p) : -1.0f;
					float a = 0.0f, r = 0.0f, u = 0.0f;
					if (distance > 0.0f && framed)
					{
						const float tx = std::floor(request.x0 + i * request.step) + 0.5f;
						const float ty = std::floor(request.y0 + j * request.step) + 0.5f;
						const float view[3]{ (tx / p.width * 2.0f - 1.0f) / p.sx * distance, (1.0f - ty / p.height * 2.0f) / p.sy * distance, -distance };
						float world[3]{};
						rotate_by(eye.orientation, view, world);
						float rel[3]{};
						for (int k = 0; k < 3; ++k)
						{
							rel[k] = eye.position[k] + world[k] - request.points.sight_eye[k];
						}
						a = rel[0] * along[0] + rel[1] * along[1] + rel[2] * along[2];
						r = rel[0] * right[0] + rel[1] * right[1] + rel[2] * right[2];
						u = rel[0] * up[0] + rel[1] * up[1] + rel[2] * up[2];
					}
					// The sample's ray in the optic frame, as slopes off the line (the eye's own place aside).
					float sr = 0.0f, su = 0.0f;
					if (framed)
					{
						const float tx = std::floor(request.x0 + i * request.step) + 0.5f;
						const float ty = std::floor(request.y0 + j * request.step) + 0.5f;
						const float view[3]{ (tx / p.width * 2.0f - 1.0f) / p.sx, (1.0f - ty / p.height * 2.0f) / p.sy, -1.0f };
						float ray[3]{};
						rotate_by(eye.orientation, view, ray);
						const float ra = ray[0] * along[0] + ray[1] * along[1] + ray[2] * along[2];
						if (ra > 1e-4f)
						{
							sr = (ray[0] * right[0] + ray[1] * right[1] + ray[2] * right[2]) / ra;
							su = (ray[0] * up[0] + ray[1] * up[1] + ray[2] * up[2]) / ra;
						}
					}
					std::fprintf(file, "%d %d %.7f %.4f %.4f %.4f %.4f %d %.5f %.5f\n", i, j, depth, distance, a, r, u,
						static_cast<int>(depths[grid_side * grid_side + j * grid_side + i]), sr, su);
				}
			}
			std::fclose(file);
			++grid_state.written;
			grid_state.last = std::string("written ") + request.path;
		}

		// Render thread: the armed grid's dispatch on this frame's depth, its readback on a later frame.
		void optic_grid(ID3D11DeviceContext* context, ID3D11Device* device, const math::projection& p, const pose& eye)
		{
			const std::lock_guard guard(grid_lock);
			if (grid_state.pending)
			{
				D3D11_MAPPED_SUBRESOURCE mapped{};
				if (SUCCEEDED(context->Map(gg.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped)))
				{
					static float depths[grid_side * grid_side * 2];
					std::memcpy(depths, mapped.pData, sizeof(depths));
					context->Unmap(gg.staging.Get(), 0);
					grid_state.pending = false;
					write_grid(grid_state, depths);
				}
				return;
			}
			if (!grid_state.armed || !create_grid(device) || !g.depth_view_of || (grid_state.from_eye && !grid_state.eye_captured))
			{
				return;
			}
			if (gg.stencil_view_of != g.depth_view_of)
			{
				gg.stencil_view.Reset();
				D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
				srv.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
				srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
				srv.Texture2D.MipLevels = 1;
				if (FAILED(device->CreateShaderResourceView(g.depth_view_of, &srv, &gg.stencil_view)))
				{
					grid_state.last = "no stencil view";
					grid_state.armed = false;
					return;
				}
				gg.stencil_view_of = g.depth_view_of;
			}
			const body::weapon_points points = body::latest_weapon_points();
			float along[3]{}, right[3]{}, up[3]{};
			if (!optic_frame(points, along, right, up))
			{
				return;
			}
			// The line's point 15 cm ahead of the game's eye point, in this eye.
			float world[3]{}, view[3]{};
			const float lift = physical_stance_lift();
			for (int k = 0; k < 3; ++k)
			{
				world[k] = points.sight_eye[k] + along[k] * 0.15f - eye.position[k] + (k == 1 ? lift : 0.0f);
			}
			rotate_into_eye(eye.orientation, world, view);
			if (!(-view[2] > 0.01f))
			{
				return;
			}
			const float cx = (p.sx * view[0] / -view[2] * 0.5f + 0.5f) * p.width;
			const float cy = (0.5f - p.sy * view[1] / -view[2] * 0.5f) * p.height;
			grid_state.x0 = cx - grid_state.step * (grid_side - 1) * 0.5f;
			grid_state.y0 = cy - grid_state.step * (grid_side - 1) * 0.5f;
			grid_state.projection = p;
			grid_state.eye = eye;
			grid_state.eye.position[1] -= physical_stance_lift(); // the gun's points are in tracking space without the lift
			grid_state.points = points;

			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(context->Map(gg.layout.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
			{
				return;
			}
			const float layout[4]{ grid_state.x0, grid_state.y0, grid_state.step, 0.0f };
			std::memcpy(mapped.pData, layout, sizeof(layout));
			context->Unmap(gg.layout.Get(), 0);
			ComPtr<ID3D11ComputeShader> old_shader;
			context->CSGetShader(&old_shader, nullptr, nullptr);
			ComPtr<ID3D11ShaderResourceView> old_srv;
			context->CSGetShaderResources(0, 1, &old_srv);
			ComPtr<ID3D11UnorderedAccessView> old_uav;
			context->CSGetUnorderedAccessViews(0, 1, &old_uav);
			ComPtr<ID3D11Buffer> old_cb;
			context->CSGetConstantBuffers(0, 1, &old_cb);
			context->CSSetShader(gg.shader.Get(), nullptr, 0);
			ID3D11ShaderResourceView* const srvs[2]{ grid_state.from_eye ? gg.eye_depth_view.Get() : g.depth_view.Get(),
				grid_state.from_eye ? gg.eye_stencil_view.Get() : gg.stencil_view.Get() };
			context->CSSetShaderResources(0, 2, srvs);
			ID3D11UnorderedAccessView* const uav = gg.depths_view.Get();
			context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
			ID3D11Buffer* const cb = gg.layout.Get();
			context->CSSetConstantBuffers(0, 1, &cb);
			context->Dispatch(grid_side / 8, grid_side / 8, 1);
			ID3D11ShaderResourceView* const no_srvs[2]{};
			context->CSSetShaderResources(0, 2, no_srvs);
			context->CSSetShader(old_shader.Get(), nullptr, 0);
			ID3D11ShaderResourceView* const restored_srv = old_srv.Get();
			context->CSSetShaderResources(0, 1, &restored_srv);
			ID3D11UnorderedAccessView* const restored_uav = old_uav.Get();
			context->CSSetUnorderedAccessViews(0, 1, &restored_uav, nullptr);
			ID3D11Buffer* const restored_cb = old_cb.Get();
			context->CSSetConstantBuffers(0, 1, &restored_cb);
			context->CopyResource(gg.staging.Get(), gg.depths.Get());
			grid_state.armed = false;
			grid_state.pending = true;
		}

		std::atomic<float> hit{ -1.0f };
		std::atomic<ULONGLONG> hit_at{};
		std::atomic<unsigned long long> dispatches{};
		std::atomic<unsigned long long> readbacks{};

		bool create(ID3D11Device* device)
		{
			if (g.shader)
			{
				return true;
			}
			if (g.failed)
			{
				return false;
			}
			ComPtr<ID3DBlob> code, errors;
			if (FAILED(D3DCompile(shader_source, sizeof(shader_source) - 1, "aim_depth", nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
			{
				log::write("aim depth: shader compile failed: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
				g.failed = true;
				return false;
			}
			D3D11_BUFFER_DESC cb{};
			cb.ByteWidth = math::samples * 16;
			cb.Usage = D3D11_USAGE_DYNAMIC;
			cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			D3D11_BUFFER_DESC out{};
			out.ByteWidth = math::samples * 4;
			out.Usage = D3D11_USAGE_DEFAULT;
			out.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
			D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
			uav.Format = DXGI_FORMAT_R32_FLOAT;
			uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
			uav.Buffer.NumElements = math::samples;
			D3D11_BUFFER_DESC staging{};
			staging.ByteWidth = math::samples * 4;
			staging.Usage = D3D11_USAGE_STAGING;
			staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			bool ok = SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &g.shader))
				&& SUCCEEDED(device->CreateBuffer(&cb, nullptr, &g.texels)) && SUCCEEDED(device->CreateBuffer(&out, nullptr, &g.depths))
				&& SUCCEEDED(device->CreateUnorderedAccessView(g.depths.Get(), &uav, &g.depths_view));
			for (int i = 0; i < gpu::ring && ok; ++i)
			{
				ok = SUCCEEDED(device->CreateBuffer(&staging, nullptr, &g.staging[i]));
			}
			if (!ok)
			{
				log::write("aim depth: creating the GPU objects failed");
				g = gpu{};
				g.failed = true;
				return false;
			}
			log::write("aim depth: ready");
			return true;
		}

		bool depth_view_for(ID3D11Device* device, ID3D11Resource* resource)
		{
			if (g.depth_view && g.depth_view_of == resource)
			{
				return true;
			}
			g.depth_view.Reset();
			g.depth_view_of = nullptr;
			D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
			srv.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
			srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
			srv.Texture2D.MipLevels = 1;
			if (FAILED(device->CreateShaderResourceView(resource, &srv, &g.depth_view)))
			{
				return false;
			}
			g.depth_view_of = resource;
			return true;
		}

		// Earlier dispatches whose copies are done: their hit distance.
		void collect(ID3D11DeviceContext* context)
		{
			for (int k = 1; k <= gpu::ring; ++k)
			{
				const int i = (g.next + k) % gpu::ring; // oldest first
				if (!g.pending[i])
				{
					continue;
				}
				D3D11_MAPPED_SUBRESOURCE mapped{};
				if (FAILED(context->Map(g.staging[i].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped)))
				{
					continue;
				}
				float depths[math::samples];
				std::memcpy(depths, mapped.pData, sizeof(depths));
				context->Unmap(g.staging[i].Get(), 0);
				g.pending[i] = false;
				++readbacks;
				hit = math::hit_distance(g.sets[i], depths, g.projections[i]);
				hit_at = GetTickCount64();
			}
		}
	}

	void aim_depth_on_hud_targets(ID3D11DeviceContext* context, ID3D11DepthStencilView* depth)
	{
		if (!depth)
		{
			return;
		}
		++frames;
		ComPtr<ID3D11Resource> resource;
		depth->GetResource(&resource);
		{
			const std::lock_guard guard(report_lock);
			depth->GetDesc(&view_desc);
			ComPtr<ID3D11Texture2D> texture;
			if (SUCCEEDED(resource.As(&texture)))
			{
				texture->GetDesc(&texture_desc);
				seen = true;
			}
		}
		if (!enabled.load(std::memory_order_relaxed) || texture_desc.SampleDesc.Count != 1 || texture_desc.Format != DXGI_FORMAT_R24G8_TYPELESS
			|| !(texture_desc.BindFlags & D3D11_BIND_SHADER_RESOURCE))
		{
			return;
		}
		ComPtr<ID3D11Device> device;
		context->GetDevice(&device);
		if (!create(device.Get()) || !depth_view_for(device.Get(), resource.Get()))
		{
			return;
		}
		collect(context);

		// This frame's samples: the shot line, projected into the eye whose depth this is (the second eye
		// in pair rendering, the eye of the copy otherwise).
		float start[3], direction[3], m[16];
		const rendered_view view = latest_rendered_view();
		if (!view.stereo || !world_projection(m))
		{
			return;
		}
		const pose& eye = view.pair ? view.second_pose : view.eye_pose;
		math::projection p;
		p.sx = m[0];
		p.sy = m[5];
		p.a = m[10];
		p.b = m[14];
		p.width = static_cast<float>(texture_desc.Width);
		p.height = static_cast<float>(texture_desc.Height);
		{
			bool grid_wanted = false;
			{
				const std::lock_guard guard(grid_lock);
				grid_wanted = grid_state.armed || grid_state.pending;
			}
			if (grid_wanted)
			{
				context->OMSetRenderTargets(0, nullptr, nullptr);
				optic_grid(context, device.Get(), p, eye);
			}
		}
		if (!input::shot_line(start, direction) || g.pending[g.next])
		{
			return;
		}
		const float eye_position[3]{ eye.position[0], eye.position[1], eye.position[2] };
		const float eye_orientation[4]{ eye.orientation[0], eye.orientation[1], eye.orientation[2], eye.orientation[3] };
		const math::sample_set set = math::make_samples(start, direction, eye_position, eye_orientation, p);

		D3D11_MAPPED_SUBRESOURCE mapped{};
		if (FAILED(context->Map(g.texels.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
		{
			return;
		}
		auto* texels = static_cast<float*>(mapped.pData);
		for (int i = 0; i < math::samples; ++i)
		{
			texels[i * 4 + 0] = set.texel[i][0];
			texels[i * 4 + 1] = set.texel[i][1];
			texels[i * 4 + 2] = set.on_screen[i] ? 1.0f : 0.0f;
			texels[i * 4 + 3] = 0.0f;
		}
		context->Unmap(g.texels.Get(), 0);

		// The depth is the bound depth target (the HUD is about to bind it again): unbind the targets for the
		// read, and keep the game's compute state as it was.
		ComPtr<ID3D11DeviceContext1> context1;
		context->QueryInterface(IID_PPV_ARGS(&context1));
		ComPtr<ID3D11ComputeShader> old_shader;
		context->CSGetShader(&old_shader, nullptr, nullptr);
		ComPtr<ID3D11ShaderResourceView> old_srv;
		context->CSGetShaderResources(0, 1, &old_srv);
		ComPtr<ID3D11UnorderedAccessView> old_uav;
		context->CSGetUnorderedAccessViews(0, 1, &old_uav);
		ID3D11Buffer* old_cb{};
		UINT old_first{}, old_count{};
		if (context1)
		{
			context1->CSGetConstantBuffers1(0, 1, &old_cb, &old_first, &old_count);
		}
		else
		{
			context->CSGetConstantBuffers(0, 1, &old_cb);
		}

		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->CSSetShader(g.shader.Get(), nullptr, 0);
		ID3D11ShaderResourceView* const srv = g.depth_view.Get();
		context->CSSetShaderResources(0, 1, &srv);
		ID3D11UnorderedAccessView* const uav = g.depths_view.Get();
		context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
		ID3D11Buffer* const cb = g.texels.Get();
		context->CSSetConstantBuffers(0, 1, &cb);
		context->Dispatch(1, 1, 1);

		ID3D11ShaderResourceView* const no_srv = nullptr;
		context->CSSetShaderResources(0, 1, &no_srv); // the depth goes back to being a target
		context->CSSetShader(old_shader.Get(), nullptr, 0);
		ID3D11ShaderResourceView* const restored_srv = old_srv.Get();
		context->CSSetShaderResources(0, 1, &restored_srv);
		ID3D11UnorderedAccessView* const restored_uav = old_uav.Get();
		context->CSSetUnorderedAccessViews(0, 1, &restored_uav, nullptr);
		if (context1 && old_count)
		{
			context1->CSSetConstantBuffers1(0, 1, &old_cb, &old_first, &old_count);
		}
		else
		{
			context->CSSetConstantBuffers(0, 1, &old_cb);
		}
		if (old_cb)
		{
			old_cb->Release();
		}

		context->CopyResource(g.staging[g.next].Get(), g.depths.Get());
		g.sets[g.next] = set;
		g.projections[g.next] = p;
		g.pending[g.next] = true;
		g.next = (g.next + 1) % gpu::ring;
		++dispatches;
	}

	std::string aim_depth_optic_grid(const std::string& argument)
	{
		char path[260]{};
		char source[16]{};
		float step = 4.0f;
		if (sscanf_s(argument.c_str(), "%259s %f %15s", path, static_cast<unsigned>(sizeof(path)), &step, source, static_cast<unsigned>(sizeof(source))) < 1
			|| !(step > 0.5f && step < 64.0f))
		{
			return "usage: depthprobe optic <file> [step px, default 4] [eye: the right eye render's depth-stencil, with the gun]";
		}
		const std::lock_guard guard(grid_lock);
		std::memcpy(grid_state.path, path, sizeof(path));
		grid_state.step = step;
		grid_state.from_eye = std::strcmp(source, "eye") == 0;
		grid_state.eye_captured = false;
		grid_state.armed = true;
		grid_state.pending = false;
		grid_state.last = "armed";
		return "optic grid armed: written at the next HUD frame with a sight line (depthprobe shows written=)";
	}

	void aim_depth_capture_eye(ID3D11DeviceContext* context, ID3D11DepthStencilView* depth, int eye)
	{
		if (!depth || eye != 1)
		{
			return;
		}
		const std::lock_guard guard(grid_lock);
		if (!grid_state.armed || !grid_state.from_eye || grid_state.eye_captured)
		{
			return;
		}
		ComPtr<ID3D11Resource> resource;
		depth->GetResource(&resource);
		ComPtr<ID3D11Texture2D> texture;
		if (FAILED(resource.As(&texture)))
		{
			return;
		}
		D3D11_TEXTURE2D_DESC desc{};
		texture->GetDesc(&desc);
		if (desc.Format != DXGI_FORMAT_R24G8_TYPELESS || desc.SampleDesc.Count != 1)
		{
			grid_state.last = "eye depth format " + std::to_string(static_cast<int>(desc.Format)) + " samples " + std::to_string(desc.SampleDesc.Count);
			return;
		}
		ComPtr<ID3D11Device> device;
		context->GetDevice(&device);
		D3D11_TEXTURE2D_DESC have{};
		if (gg.eye_copy)
		{
			gg.eye_copy->GetDesc(&have);
		}
		if (!gg.eye_copy || have.Width != desc.Width || have.Height != desc.Height)
		{
			gg.eye_copy.Reset();
			gg.eye_depth_view.Reset();
			gg.eye_stencil_view.Reset();
			D3D11_TEXTURE2D_DESC copy = desc;
			copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			copy.CPUAccessFlags = 0;
			copy.MiscFlags = 0;
			copy.Usage = D3D11_USAGE_DEFAULT;
			copy.MipLevels = 1;
			copy.ArraySize = 1;
			D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
			srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
			srv.Texture2D.MipLevels = 1;
			if (FAILED(device->CreateTexture2D(&copy, nullptr, &gg.eye_copy)))
			{
				grid_state.last = "no eye depth copy";
				return;
			}
			srv.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
			const bool depth_ok = SUCCEEDED(device->CreateShaderResourceView(gg.eye_copy.Get(), &srv, &gg.eye_depth_view));
			srv.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
			if (!depth_ok || FAILED(device->CreateShaderResourceView(gg.eye_copy.Get(), &srv, &gg.eye_stencil_view)))
			{
				gg.eye_copy.Reset();
				grid_state.last = "no eye depth views";
				return;
			}
		}
		D3D11_DEPTH_STENCIL_VIEW_DESC view{};
		depth->GetDesc(&view);
		if (desc.MipLevels == 1 && desc.ArraySize == 1)
		{
			context->CopyResource(gg.eye_copy.Get(), texture.Get());
		}
		else
		{
			context->CopySubresourceRegion(gg.eye_copy.Get(), 0, 0, 0, 0, texture.Get(), view.Texture2D.MipSlice, nullptr);
		}
		grid_state.eye_captured = true;
		grid_state.last = "eye depth copied " + std::to_string(desc.Width) + "x" + std::to_string(desc.Height);
	}

	bool aim_hit_distance(float& distance)
	{
		distance = hit.load(std::memory_order_relaxed);
		return enabled.load(std::memory_order_relaxed) && distance > 0.0f && GetTickCount64() - hit_at.load(std::memory_order_relaxed) < 300;
	}

	void set_aim_depth(bool on)
	{
		enabled = on;
	}

	std::string aim_depth_report()
	{
		const std::lock_guard guard(report_lock);
		char text[600];
		std::snprintf(text, sizeof(text),
			"aim_depth=%d frames=%llu dispatches=%llu readbacks=%llu hit=%.2f age_ms=%llu | depth %ux%u format=%d samples=%u bind=0x%x",
			enabled.load() ? 1 : 0, frames.load(), dispatches.load(), readbacks.load(), hit.load(), static_cast<unsigned long long>(GetTickCount64() - hit_at.load()),
			texture_desc.Width, texture_desc.Height, static_cast<int>(texture_desc.Format), texture_desc.SampleDesc.Count, texture_desc.BindFlags);
		std::string out = text;
		{
			const std::lock_guard grid_guard(grid_lock);
			out += "\noptic grid: armed=" + std::to_string(grid_state.armed ? 1 : 0) + " pending=" + std::to_string(grid_state.pending ? 1 : 0)
				+ " written=" + std::to_string(grid_state.written) + " " + grid_state.last;
		}
		float m[16]{};
		if (world_projection(m))
		{
			char rows[160];
			std::snprintf(rows, sizeof(rows), "\nprojection sx=%.4f sy=%.4f a=%.4f b=%.4f", m[0], m[5], m[10], m[14]);
			out += rows;
		}
		return out;
	}
}
