#include "stereo/eyepiece_finder.hpp"

#include <windows.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include "common/log.hpp"

namespace bfvr::stereo
{
	using Microsoft::WRL::ComPtr;
	namespace math = eyepiece_math;

	namespace
	{
		constexpr int side = math::side;
		constexpr ULONGLONG interval_ms = 100;

		// Depth (R24) and stencil of each grid texel: side x side, then the stencils.
		constexpr char shader_source[] = R"(
Texture2D<float> scene_depth : register(t0);
Texture2D<uint2> scene_stencil : register(t1);
cbuffer grid : register(b0) { float4 layout; }; // x0, y0 (texel of sample 0), step, -
RWBuffer<float> values : register(u0);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	uint w, h;
	scene_depth.GetDimensions(w, h);
	int2 t = int2(layout.xy + float2(id.xy) * layout.z);
	bool inside = t.x >= 0 && t.y >= 0 && t.x < int(w) && t.y < int(h);
	uint i = id.y * 128 + id.x;
	values[i] = inside ? scene_depth.Load(int3(t, 0)) : -1.0;
	values[16384 + i] = inside ? float(scene_stencil.Load(int3(t, 0)).y) : -1.0;
}
)";

		struct gpu
		{
			ComPtr<ID3D11Device> device;
			ComPtr<ID3D11ComputeShader> shader;
			ComPtr<ID3D11Buffer> layout;
			ComPtr<ID3D11Buffer> values;
			ComPtr<ID3D11UnorderedAccessView> values_view;
			ComPtr<ID3D11Buffer> staging;
			ComPtr<ID3D11Texture2D> copy;
			ComPtr<ID3D11ShaderResourceView> depth_view, stencil_view;
			bool failed{};
		} g;

		struct flight
		{
			bool pending{};
			eyepiece_request request;
			float x0{}, y0{}, step{};
		} in_flight;

		std::mutex lock;
		math::memory memory;
		std::atomic<bool> enabled{ true };
		ULONGLONG last_dispatch{};
		unsigned long long dispatches{}, readings{}, found{};
		math::eyepiece last;
		std::uint64_t last_key{};
		float last_gun[3]{};

		bool create(ID3D11Device* device)
		{
			if (g.device.Get() != device)
			{
				g = gpu{};
				g.device = device;
			}
			if (g.shader)
			{
				return true;
			}
			if (g.failed)
			{
				return false;
			}
			ComPtr<ID3DBlob> code, errors;
			if (FAILED(D3DCompile(shader_source, sizeof(shader_source) - 1, "eyepiece_finder", nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
			{
				log::write("eyepiece finder: shader failed: %s", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
				g.failed = true;
				return false;
			}
			D3D11_BUFFER_DESC cb{};
			cb.ByteWidth = 16;
			cb.Usage = D3D11_USAGE_DYNAMIC;
			cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
			cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			D3D11_BUFFER_DESC out{};
			out.ByteWidth = side * side * 8;
			out.Usage = D3D11_USAGE_DEFAULT;
			out.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
			D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
			uav.Format = DXGI_FORMAT_R32_FLOAT;
			uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
			uav.Buffer.NumElements = side * side * 2;
			D3D11_BUFFER_DESC staging{};
			staging.ByteWidth = out.ByteWidth;
			staging.Usage = D3D11_USAGE_STAGING;
			staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			if (!(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &g.shader))
					&& SUCCEEDED(device->CreateBuffer(&cb, nullptr, &g.layout)) && SUCCEEDED(device->CreateBuffer(&out, nullptr, &g.values))
					&& SUCCEEDED(device->CreateUnorderedAccessView(g.values.Get(), &uav, &g.values_view))
					&& SUCCEEDED(device->CreateBuffer(&staging, nullptr, &g.staging))))
			{
				log::write("eyepiece finder: creating the GPU objects failed");
				g = gpu{};
				g.failed = true;
				return false;
			}
			return true;
		}

		bool copy_depth(ID3D11DeviceContext* context, ID3D11Device* device, ID3D11DepthStencilView* depth)
		{
			ComPtr<ID3D11Resource> resource;
			depth->GetResource(&resource);
			ComPtr<ID3D11Texture2D> texture;
			if (FAILED(resource.As(&texture)))
			{
				return false;
			}
			D3D11_TEXTURE2D_DESC desc{};
			texture->GetDesc(&desc);
			if (desc.Format != DXGI_FORMAT_R24G8_TYPELESS || desc.SampleDesc.Count != 1 || desc.ArraySize != 1)
			{
				return false;
			}
			D3D11_TEXTURE2D_DESC have{};
			if (g.copy)
			{
				g.copy->GetDesc(&have);
			}
			if (!g.copy || have.Width != desc.Width || have.Height != desc.Height || have.MipLevels != desc.MipLevels)
			{
				g.copy.Reset();
				g.depth_view.Reset();
				g.stencil_view.Reset();
				D3D11_TEXTURE2D_DESC copy = desc;
				copy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
				copy.CPUAccessFlags = 0;
				copy.MiscFlags = 0;
				copy.Usage = D3D11_USAGE_DEFAULT;
				D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
				srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
				srv.Texture2D.MipLevels = 1;
				if (FAILED(device->CreateTexture2D(&copy, nullptr, &g.copy)))
				{
					return false;
				}
				srv.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
				const bool depth_ok = SUCCEEDED(device->CreateShaderResourceView(g.copy.Get(), &srv, &g.depth_view));
				srv.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
				if (!depth_ok || FAILED(device->CreateShaderResourceView(g.copy.Get(), &srv, &g.stencil_view)))
				{
					g.copy.Reset();
					return false;
				}
			}
			// A depth-stencil copies only whole (the runtime refuses a region of one).
			context->CopyResource(g.copy.Get(), texture.Get());
			return true;
		}

		void dispatch(ID3D11DeviceContext* context, float x0, float y0, float step)
		{
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (FAILED(context->Map(g.layout.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
			{
				return;
			}
			const float layout[4]{ x0, y0, step, 0.0f };
			std::memcpy(mapped.pData, layout, sizeof(layout));
			context->Unmap(g.layout.Get(), 0);
			// The game's compute state as it was.
			ComPtr<ID3D11ComputeShader> old_shader;
			context->CSGetShader(&old_shader, nullptr, nullptr);
			ComPtr<ID3D11ShaderResourceView> old_srv[2];
			{
				ID3D11ShaderResourceView* views[2]{};
				context->CSGetShaderResources(0, 2, views);
				old_srv[0].Attach(views[0]);
				old_srv[1].Attach(views[1]);
			}
			ComPtr<ID3D11UnorderedAccessView> old_uav;
			context->CSGetUnorderedAccessViews(0, 1, &old_uav);
			ComPtr<ID3D11DeviceContext1> context1;
			context->QueryInterface(IID_PPV_ARGS(&context1));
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
			context->CSSetShader(g.shader.Get(), nullptr, 0);
			ID3D11ShaderResourceView* const srvs[2]{ g.depth_view.Get(), g.stencil_view.Get() };
			context->CSSetShaderResources(0, 2, srvs);
			ID3D11UnorderedAccessView* const uav = g.values_view.Get();
			context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
			ID3D11Buffer* const cb = g.layout.Get();
			context->CSSetConstantBuffers(0, 1, &cb);
			context->Dispatch(side / 8, side / 8, 1);
			context->CSSetShader(old_shader.Get(), nullptr, 0);
			ID3D11ShaderResourceView* const restored[2]{ old_srv[0].Get(), old_srv[1].Get() };
			context->CSSetShaderResources(0, 2, restored);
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
			context->CopyResource(g.staging.Get(), g.values.Get());
		}

		void analyse(const float* values)
		{
			const eyepiece_request& r = in_flight.request;
			static std::vector<math::sample> grid(side * side);
			for (int j = 0; j < side; ++j)
			{
				for (int i = 0; i < side; ++i)
				{
					const int k = j * side + i;
					const float depth = values[k];
					const float stencil = values[side * side + k];
					const float tx = std::floor(in_flight.x0 + i * in_flight.step) + 0.5f;
					const float ty = std::floor(in_flight.y0 + j * in_flight.step) + 0.5f;
					const float ndc_x = (tx - r.viewport[0]) / r.viewport[2] * 2.0f - 1.0f;
					const float ndc_y = 1.0f - (ty - r.viewport[1]) / r.viewport[3] * 2.0f;
					const float distance = depth >= 0.0f ? r.depth_b / (depth + r.depth_a) : -1.0f;
					const bool first_person = stencil >= 0.0f && (static_cast<int>(stencil) & 0x20) != 0;
					grid[k] = math::make_sample(ndc_x, ndc_y, std::isfinite(distance) ? distance : -1.0f, first_person, r.sx, r.sy, r.frame);
				}
			}
			float eye[3]{};
			math::eye_in_frame(r.frame, eye);
			const math::eyepiece e = math::find(grid.data(), side / 2, side / 2, eye);
			const std::lock_guard guard(lock);
			++readings;
			last = e;
			last_key = r.key;
			if (e.found == math::kind::none)
			{
				return;
			}
			++found;
			const math::frame& f = r.frame;
			float view[3]{};
			for (int c = 0; c < 3; ++c)
			{
				view[c] = f.eye_point[c] + f.along[c] * e.along + f.right[c] * e.centre[0] + f.up[c] * e.centre[1];
			}
			float gun[3]{};
			for (int row = 0; row < 3; ++row)
			{
				gun[row] = r.view_to_gun[row][0] * view[0] + r.view_to_gun[row][1] * view[1] + r.view_to_gun[row][2] * view[2] + r.view_to_gun[row][3];
			}
			std::memcpy(last_gun, gun, sizeof(gun));
			math::observe(memory, r.key, gun, e.radius);
		}
	}

	bool eyepiece_finder_wants(std::uint64_t key)
	{
		if (!enabled.load(std::memory_order_relaxed) || key == 0 || in_flight.pending || g.failed || GetTickCount64() - last_dispatch < interval_ms)
		{
			return false;
		}
		const std::lock_guard guard(lock);
		const math::entry* e = math::lookup(memory, key);
		return !e || !e->confirmed;
	}

	void eyepiece_finder_step(ID3D11DeviceContext* context, ID3D11DepthStencilView* depth, const eyepiece_request* request)
	{
		if (in_flight.pending && g.staging)
		{
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (SUCCEEDED(context->Map(g.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped)))
			{
				static float values[side * side * 2];
				std::memcpy(values, mapped.pData, sizeof(values));
				context->Unmap(g.staging.Get(), 0);
				in_flight.pending = false;
				analyse(values);
			}
			return;
		}
		if (!request || !depth || !enabled.load(std::memory_order_relaxed))
		{
			return;
		}
		ComPtr<ID3D11Device> device;
		context->GetDevice(&device);
		if (!device || !create(device.Get()))
		{
			return;
		}
		// The grid round the line's point 15 cm ahead of the eye point; wide enough for the eyepiece from this eye.
		const math::frame& f = request->frame;
		float point[3]{};
		for (int c = 0; c < 3; ++c)
		{
			point[c] = f.eye_point[c] + f.along[c] * 0.15f;
		}
		float eye[3]{};
		math::eye_in_frame(f, eye);
		if (!(-point[2] > 0.02f))
		{
			return;
		}
		const float ndc_x = request->sx * point[0] / -point[2], ndc_y = request->sy * point[1] / -point[2];
		const float cx = request->viewport[0] + (ndc_x * 0.5f + 0.5f) * request->viewport[2];
		const float cy = request->viewport[1] + (0.5f - ndc_y * 0.5f) * request->viewport[3];
		const float to_optic = 0.15f - eye[0]; // the eye's distance to a typical eyepiece
		const float half_slope = (std::min)(0.35f, (std::max)(0.08f, 0.05f / to_optic));
		const float step = (std::max)(1.0f, half_slope * request->sx * request->viewport[2] * 0.5f / (side / 2));
		if (!copy_depth(context, device.Get(), depth))
		{
			return;
		}
		in_flight.request = *request;
		in_flight.x0 = cx - step * (side / 2);
		in_flight.y0 = cy - step * (side / 2);
		in_flight.step = step;
		dispatch(context, in_flight.x0, in_flight.y0, step);
		in_flight.pending = true;
		last_dispatch = GetTickCount64();
		const std::lock_guard guard(lock);
		++dispatches;
	}

	bool eyepiece_measured(std::uint64_t key, float (&centre_gun)[3], float& radius)
	{
		if (!enabled.load(std::memory_order_relaxed))
		{
			return false;
		}
		const std::lock_guard guard(lock);
		const math::entry* e = math::lookup(memory, key);
		if (!e || !e->confirmed)
		{
			return false;
		}
		std::memcpy(centre_gun, e->centre, sizeof(centre_gun));
		radius = e->radius;
		return true;
	}

	void set_eyepiece_finder(bool on)
	{
		enabled = on;
	}

	std::string eyepiece_finder_report()
	{
		const std::lock_guard guard(lock);
		const math::entry* e = math::lookup(memory, last_key);
		char text[400];
		std::snprintf(text, sizeof(text),
			"eyepiece_finder=%d dispatches=%llu readings=%llu found=%llu last=%d along=%.4f centre=(%.4f %.4f) radius=%.4f edge=%d gun=(%.4f %.4f %.4f) | key=%016llx agreeing=%d confirmed=%d",
			enabled.load() ? 1 : 0, dispatches, readings, found, static_cast<int>(last.found), last.along, last.centre[0], last.centre[1], last.radius, last.edge,
			last_gun[0], last_gun[1], last_gun[2], static_cast<unsigned long long>(last_key), e ? e->agreeing : 0, e && e->confirmed ? 1 : 0);
		return text;
	}
}
