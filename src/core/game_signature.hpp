#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// A byte signature ("48 8B 05 ?? ?? ?? ?? C3": ?? matches any byte) and its search in a block of memory.
// Engine-free: src/core/game_addresses.cpp runs it over the game's code, tests/game_signature_test.cpp over made-up bytes.
namespace bfvr::game
{
	struct signature
	{
		std::vector<std::uint8_t> bytes;
		std::vector<bool> fixed; // false: any byte
		std::size_t anchor_at{};  // the longest run of fixed bytes, searched first
		std::size_t anchor_length{};

		bool empty() const { return bytes.empty(); }
	};

	// Parses "48 8B ?? C3"; an empty signature for text that is not one.
	signature parse_signature(std::string_view text);

	// Offsets in [begin, begin + size) where the signature matches, at most `limit`, in order.
	std::vector<std::size_t> find_signature(const std::uint8_t* begin, std::size_t size, const signature& sig, std::size_t limit = 2);

	// Whether the signature matches at this exact place.
	bool matches_at(const std::uint8_t* at, const signature& sig);
}
