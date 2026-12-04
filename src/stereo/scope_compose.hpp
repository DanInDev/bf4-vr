#pragma once

#include <d3d11.h>

#include <cstdint>
#include <string>

#include "stereo/scope.hpp"

namespace bfvr::stereo
{
	// Render thread, right after the scope render tonemapped into the back buffer: copies the lens
	// circle (crop of the height, aspect = the render's tan(h)/tan(v)) out of the middle and draws it
	// round, premultiplied, with a dot at the centre (the sight line) into the scope image.
	// The context's pipeline state is restored. False when the image could not be made.
	bool compose_scope(ID3D11DeviceContext* context, ID3D11Texture2D* back_buffer, float aspect, const scope_request& request);
	// Builds the pipeline ahead of the first magnified sight (its shaders compile at run time): headset 2026-12-04,
	// made at the first raise it froze the game long enough to flicker the view.
	void prepare_scope_compose(ID3D11Device* device);

	struct scope_image
	{
		ID3D11Texture2D* texture{}; // owned here; valid until the device goes away
		std::uint64_t frame{};      // moves on with every new image
		pose quad;                  // where the lens was when this image was planned
		float quad_size{};
		int eye{};                  // the eye behind the sight
		float lens_tan{};           // #139: the world angle (tangent) from the picture's centre to its disc edge
		float magnification{};      // #139: the power it was rendered at (the disc spans lens_tan * magnification of view)
		float picture[4]{ 0.0f, 0.0f, 0.0f, 1.0f }; // #158: the scope camera's orientation in the eye's view space (x y z w)
		std::uint64_t at{};         // GetTickCount64 of the image
	};
	scope_image latest_scope_image();
	// #166: a night-vision or thermal sight's picture gets its look (green intensifier, white-hot); false = the day picture.
	void set_scope_vision(bool on);

	std::string scope_compose_report();
}
