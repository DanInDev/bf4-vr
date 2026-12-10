#pragma once

#include <cstdint>
#include <string>

// Engine addresses for the running BF4 build. The mod names every address as it is in build 179547 (bf4.exe linked
// 2017-02-20), where it was found and verified; this finds the same place in the build that is running, from the byte
// signatures tools/address_signatures.py made (src/core/game_signatures.inc, listed in tools/game_addresses.txt). An EA
// update that only moves code and data (1.8.2.48785, 2026-12-10: every address moved, none changed) then needs no new
// addresses. docs/tasks/port-1.8.2.48785.md.
namespace bfvr::game
{
	// The running build's address for a 179547 address in the table; 0 while it is not found (the game's code is decrypted
	// some time after start-up: callers that poll ask again) or for an address the table does not have (logged once).
	// Any thread. A found address is kept; a search that failed is tried again after a second.
	std::uintptr_t at(std::uint64_t address_179547); // 64-bit: the 32-bit bf3 build compiles the same calls

	// The same for a place inside a table entry (a vtable slot, a field of a global object): the entry's own move added.
	std::uintptr_t at(std::uint64_t entry_179547, std::uintptr_t offset);

	// Pipe "addresses": every entry, where it was found and how it was found.
	std::string report();
}
