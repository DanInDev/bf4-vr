#include "stereo/exposure_probe.hpp"

#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <vector>

#include "stereo/lens_math.hpp"

namespace bfvr::stereo::exposure_probe
{
	namespace
	{
		using Microsoft::WRL::ComPtr;

		constexpr UINT tiny = 8;
		constexpr std::size_t max_records = 96;

		struct record
		{
			int render{};
			ID3D11Resource* target{}; // identity only
			UINT mip{};
			UINT width{}, height{};
			DXGI_FORMAT format{};
			ID3D11PixelShader* shader{}; // identity only
			ID3D11Resource* read[4]{};  // tiny textures bound to the pixel shader, identity only
			ComPtr<ID3D11Texture2D> copy;
		};

		// 0 idle, 1 armed, 2 capturing, 3 done
		std::atomic<int> state{};
		std::vector<record> records;
		std::string table;
		HANDLE done{};

		float channel(const std::uint8_t* p, DXGI_FORMAT format, int c, bool& known)
		{
			known = true;
			switch (format)
			{
			case DXGI_FORMAT_R16_FLOAT:
			case DXGI_FORMAT_R16G16_FLOAT:
			case DXGI_FORMAT_R16G16B16A16_FLOAT:
			case DXGI_FORMAT_R16G16B16A16_TYPELESS:
			{
				const int count = format == DXGI_FORMAT_R16_FLOAT ? 1 : format == DXGI_FORMAT_R16G16_FLOAT ? 2 : 4;
				if (c >= count) return 0.0f;
				std::uint16_t h;
				std::memcpy(&h, p + 2 * c, 2);
				return half_to_float(h);
			}
			case DXGI_FORMAT_R32_FLOAT:
			case DXGI_FORMAT_R32G32_FLOAT:
			case DXGI_FORMAT_R32G32B32A32_FLOAT:
			{
				const int count = format == DXGI_FORMAT_R32_FLOAT ? 1 : format == DXGI_FORMAT_R32G32_FLOAT ? 2 : 4;
				if (c >= count) return 0.0f;
				float f;
				std::memcpy(&f, p + 4 * c, 4);
				return f;
			}
			default:
				known = false;
				return 0.0f;
			}
		}

		ID3D11Resource* tiny_view_resource(ID3D11View* view)
		{
			if (!view) return nullptr;
			ComPtr<ID3D11Resource> resource;
			view->GetResource(&resource);
			ComPtr<ID3D11Texture2D> texture;
			if (FAILED(resource.As(&texture))) return nullptr;
			D3D11_TEXTURE2D_DESC desc{};
			texture->GetDesc(&desc);
			return desc.Width <= tiny && desc.Height <= tiny ? resource.Get() : nullptr;
		}
	}

	namespace
	{
		std::string post_lines;
	}

	void note_post_state(const void* renderer, const void* slot, int render, bool after)
	{
		if (state.load(std::memory_order_relaxed) != 2 || !renderer || !slot) return;
		const HANDLE self = GetCurrentProcess();
		std::uint32_t view = 0;
		std::uintptr_t post = 0;
		if (!ReadProcessMemory(self, static_cast<const std::uint8_t*>(slot) + 0x5c8, &view, sizeof(view), nullptr) || view > 8
			|| !ReadProcessMemory(self, static_cast<const std::uint8_t*>(renderer) + 0x88 + 8 * view, &post, sizeof(post), nullptr) || !post) return;
		std::uint32_t index = 0;
		float exposure[2]{}, elapsed = 0.0f;
		std::uint8_t reset = 0;
		ReadProcessMemory(self, reinterpret_cast<const void*>(post + 0x48), &index, sizeof(index), nullptr);
		ReadProcessMemory(self, reinterpret_cast<const void*>(post + 0x1060), exposure, sizeof(exposure), nullptr);
		ReadProcessMemory(self, reinterpret_cast<const void*>(post + 0x1068), &reset, sizeof(reset), nullptr);
		ReadProcessMemory(self, reinterpret_cast<const void*>(post + 0x1070), &elapsed, sizeof(elapsed), nullptr);
		static const char* const names[] = { "eye1", "eye2", "scope" };
		char line[200];
		std::snprintf(line, sizeof(line), "post %-5s %-6s view %u %p ring=%u exposure=%.5g %.5g reset=%u elapsed=%.5g\n", names[render < 0 || render > 2 ? 0 : render],
			after ? "after" : "before", view, reinterpret_cast<void*>(post), index, exposure[0], exposure[1], reset, elapsed);
		post_lines += line;
	}

	bool armed()
	{
		return state.load(std::memory_order_relaxed) == 2;
	}

	void frame_begin()
	{
		int expected = 1;
		if (state.compare_exchange_strong(expected, 2))
		{
			records.clear();
			post_lines.clear();
		}
	}

	void after_draw(ID3D11DeviceContext* context, int render)
	{
		if (records.size() >= max_records) return;
		ComPtr<ID3D11RenderTargetView> view;
		context->OMGetRenderTargets(1, &view, nullptr);
		if (!view) return;
		D3D11_RENDER_TARGET_VIEW_DESC view_desc{};
		view->GetDesc(&view_desc);
		if (view_desc.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D) return;
		ComPtr<ID3D11Resource> resource;
		view->GetResource(&resource);
		ComPtr<ID3D11Texture2D> texture;
		if (FAILED(resource.As(&texture))) return;
		D3D11_TEXTURE2D_DESC desc{};
		texture->GetDesc(&desc);
		const UINT mip = view_desc.Texture2D.MipSlice;
		const UINT width = (std::max)(1u, desc.Width >> mip), height = (std::max)(1u, desc.Height >> mip);
		if (width > tiny || height > tiny) return;

		record r;
		r.render = render;
		r.target = resource.Get();
		r.mip = mip;
		r.width = width;
		r.height = height;
		r.format = view_desc.Format;
		ComPtr<ID3D11PixelShader> shader;
		context->PSGetShader(&shader, nullptr, nullptr);
		r.shader = shader.Get();
		ID3D11ShaderResourceView* inputs[8]{};
		context->PSGetShaderResources(0, 8, inputs);
		int n = 0;
		for (ID3D11ShaderResourceView* input : inputs)
		{
			if (ID3D11Resource* little = tiny_view_resource(input); little && n < 4) r.read[n++] = little;
			if (input) input->Release();
		}
		ComPtr<ID3D11Device> device;
		context->GetDevice(&device);
		D3D11_TEXTURE2D_DESC copy_desc{};
		copy_desc.Width = width;
		copy_desc.Height = height;
		copy_desc.MipLevels = 1;
		copy_desc.ArraySize = 1;
		copy_desc.Format = desc.Format;
		copy_desc.SampleDesc.Count = 1;
		copy_desc.Usage = D3D11_USAGE_STAGING;
		copy_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (desc.SampleDesc.Count == 1 && SUCCEEDED(device->CreateTexture2D(&copy_desc, nullptr, &r.copy)))
		{
			context->CopySubresourceRegion(r.copy.Get(), 0, 0, 0, 0, texture.Get(), D3D11CalcSubresource(mip, 0, desc.MipLevels), nullptr);
		}
		records.push_back(std::move(r));
	}

	void frame_end(ID3D11DeviceContext* context)
	{
		if (state.load(std::memory_order_relaxed) != 2) return;
		static const char* const names[] = { "eye1", "eye2", "scope" };
		std::string text = "exposure probe: " + std::to_string(records.size()) + " draws into targets of at most 8x8\n"
			"render target(mip) size format shader reads -> value of pixel 0 (rgba), mean of all pixels (r)\n";
		for (const record& r : records)
		{
			char line[400];
			int at = std::snprintf(line, sizeof(line), "%-5s %p(%u) %ux%u fmt%d ps %p reads", names[r.render < 0 || r.render > 2 ? 0 : r.render],
				static_cast<void*>(r.target), r.mip, r.width, r.height, static_cast<int>(r.format), static_cast<void*>(r.shader));
			for (ID3D11Resource* read : r.read)
			{
				if (read) at += std::snprintf(line + at, sizeof(line) - at, " %p", static_cast<void*>(read));
			}
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (r.copy && SUCCEEDED(context->Map(r.copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
			{
				const UINT pixel_bytes = r.format == DXGI_FORMAT_R16_FLOAT ? 2 : r.format == DXGI_FORMAT_R16G16_FLOAT || r.format == DXGI_FORMAT_R32_FLOAT ? 4
					: r.format == DXGI_FORMAT_R32G32_FLOAT || r.format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8 : r.format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 16 : 0;
				bool known = false;
				const auto* row0 = static_cast<const std::uint8_t*>(mapped.pData);
				float v[4];
				for (int c = 0; c < 4; ++c) v[c] = channel(row0, r.format, c, known);
				if (known && pixel_bytes)
				{
					double sum = 0.0;
					for (UINT y = 0; y < r.height; ++y)
					{
						for (UINT x = 0; x < r.width; ++x)
						{
							bool k = false;
							sum += channel(static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch + x * pixel_bytes, r.format, 0, k);
						}
					}
					at += std::snprintf(line + at, sizeof(line) - at, " -> %.5g %.5g %.5g %.5g mean %.5g", v[0], v[1], v[2], v[3], sum / (r.width * r.height));
				}
				else
				{
					std::uint32_t raw = 0;
					std::memcpy(&raw, row0, 4);
					at += std::snprintf(line + at, sizeof(line) - at, " -> raw %08x", raw);
				}
				context->Unmap(r.copy.Get(), 0);
			}
			else
			{
				at += std::snprintf(line + at, sizeof(line) - at, " -> (no copy)");
			}
			text += line;
			text += '\n';
		}
		records.clear();
		table = std::move(text) + post_lines;
		state = 3;
		if (done) SetEvent(done);
	}

	std::string run()
	{
		if (state.load() == 1 || state.load() == 2) return "error: a probe is running";
		table.clear();
		if (!done) done = CreateEventW(nullptr, TRUE, FALSE, nullptr); // kept: the render thread may still signal it
		ResetEvent(done);
		state = 1;
		const DWORD waited = WaitForSingleObject(done, 5000);
		int expected = 1;
		state.compare_exchange_strong(expected, 0);
		if (waited != WAIT_OBJECT_0) return "error: no eye-pass frame within 5 s";
		state = 0;
		return table;
	}
}
