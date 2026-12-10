#include "core/game_addresses.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>
#include <vector>

#include "common/log.hpp"
#include "core/game_signature.hpp"

namespace bfvr::game
{
	namespace
	{
		struct entry
		{
			const char* name;
			int kind; // 0 code, 1 RIP operand or call target, 2 class vtable (text = class name)
			std::uint64_t address; // 64-bit: the table also compiles in the x86 (BF3) build, where it is never used
			const char* text;
			long long delta;
			int disp_at;
			int ins_end;
			std::uint64_t site;
		};
		constexpr entry table[] = {
#include "core/game_signatures.inc"
		};
		constexpr std::size_t count = sizeof(table) / sizeof(table[0]);
		constexpr std::uint64_t type_list_head_179547 = 0x1423E41B8;

		struct state
		{
			std::atomic<std::uintptr_t> found{};
			std::atomic<ULONGLONG> tried_at{};
			std::atomic<int> tries{};
			const char* how = "not asked for";
		};
		state states[count];
		std::mutex search_lock;
		std::mutex unknown_lock;
		std::set<std::uintptr_t> unknown_logged;

		struct range
		{
			const std::uint8_t* begin{};
			std::size_t size{};
		};
		range code_range, rdata_range;
		bool image_read{};

		// The running bf4.exe's own sections, from its headers: the game's code (.text and the "ctr" section after it) and .rdata.
		void read_image()
		{
			if (image_read)
			{
				return;
			}
			image_read = true;
#if defined(_M_X64) // the table is BF4 x64's
			const auto* const base = reinterpret_cast<const std::uint8_t*>(GetModuleHandleW(nullptr));
			const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
			const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
			const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
			std::uintptr_t lo = 0, hi = 0;
			for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
			{
				char name[9]{};
				std::memcpy(name, section->Name, 8);
				const std::uintptr_t start = reinterpret_cast<std::uintptr_t>(base) + section->VirtualAddress;
				const std::uintptr_t end = start + section->Misc.VirtualSize;
				if (std::strcmp(name, ".text") == 0 || std::strcmp(name, "ctr") == 0)
				{
					lo = lo ? (start < lo ? start : lo) : start;
					hi = end > hi ? end : hi;
				}
				else if (std::strcmp(name, ".rdata") == 0)
				{
					rdata_range = { reinterpret_cast<const std::uint8_t*>(start), end - start };
				}
			}
			if (lo)
			{
				code_range = { reinterpret_cast<const std::uint8_t*>(lo), hi - lo };
			}
#endif
		}

		// The searches below read the game's memory directly; a page that cannot be read ends the search, not the game.
		struct search_result
		{
			std::size_t count{};
			std::size_t first{};
		};

		void find_plain(const range& where, const signature& sig, search_result* out)
		{
			const auto found = find_signature(where.begin, where.size, sig, 2);
			out->count = found.size();
			out->first = found.empty() ? 0 : found.front();
		}

		bool find_guarded(const range& where, const signature& sig, search_result* out)
		{
			__try
			{
				find_plain(where, sig, out);
				return true;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				return false;
			}
		}

		bool read_guarded(std::uintptr_t at, void* out, std::size_t size)
		{
			__try
			{
				std::memcpy(out, reinterpret_cast<const void*>(at), size);
				return true;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				return false;
			}
		}

		bool in_code(std::uintptr_t at)
		{
			const auto begin = reinterpret_cast<std::uintptr_t>(code_range.begin);
			return at >= begin && at < begin + code_range.size;
		}

		// Where an instruction the signature found points: code, its own place; data, its RIP operand or call target.
		std::uintptr_t target_of(const entry& e, std::uintptr_t match)
		{
			if (e.kind == 0)
			{
				return match + static_cast<std::uintptr_t>(e.delta);
			}
			std::int32_t disp = 0;
			if (!read_guarded(match + static_cast<std::uintptr_t>(e.disp_at), &disp, sizeof(disp)))
			{
				return 0;
			}
			return match + static_cast<std::uintptr_t>(e.ins_end) + static_cast<std::intptr_t>(disp) + static_cast<std::uintptr_t>(e.delta);
		}

		std::uintptr_t resolve_signature(const entry& e, const char** how)
		{
			const signature sig = parse_signature(e.text);
			if (sig.empty())
			{
				*how = "bad signature";
				return 0;
			}
			search_result result{};
			if (!find_guarded(code_range, sig, &result))
			{
				*how = "code unreadable";
				return 0;
			}
			if (result.count != 1)
			{
				*how = result.count == 0 ? "no match" : "more than one match";
				return 0;
			}
			const std::uintptr_t match = reinterpret_cast<std::uintptr_t>(code_range.begin) + result.first;
			*how = match == e.site ? "in place" : "moved";
			return target_of(e, match);
		}

		// A class's vtable: its TypeInfo by name in the type list (+0x00 info -> +0x00 name, +0x08 next), the getType
		// function returning it (lea rax,[TypeInfo]; ret), the one .rdata slot holding that function.
		std::uintptr_t resolve_class(const entry& e, std::uintptr_t head_global, const char** how)
		{
			std::uintptr_t typeinfo = 0, node = 0;
			if (!head_global || !read_guarded(head_global, &node, sizeof(node)))
			{
				*how = "no type list";
				return 0;
			}
			const std::size_t length = std::strlen(e.text);
			for (int steps = 0; node && steps < 20000; ++steps)
			{
				std::uintptr_t info = 0, name = 0;
				char text[96]{};
				if (!read_guarded(node, &info, sizeof(info)) || !read_guarded(info, &name, sizeof(name))
					|| !read_guarded(name, text, length + 1 < sizeof(text) ? length + 1 : sizeof(text)))
				{
					break;
				}
				if (std::memcmp(text, e.text, length) == 0 && text[length] == '\0')
				{
					typeinfo = node;
					break;
				}
				if (!read_guarded(node + 8, &node, sizeof(node)))
				{
					break;
				}
			}
			if (!typeinfo)
			{
				*how = "class not in the type list";
				return 0;
			}
			std::vector<std::uintptr_t> functions;
			const signature get_type = parse_signature("48 8D 05 ?? ?? ?? ?? C3");
			search_result step{};
			range rest = code_range;
			for (int guard = 0; guard < 100000 && rest.size >= 8; ++guard)
			{
				if (!find_guarded(rest, get_type, &step) || step.count == 0)
				{
					break;
				}
				const std::uintptr_t at = reinterpret_cast<std::uintptr_t>(rest.begin) + step.first;
				if (target_of({ "", 1, 0, "", 0, 3, 7, 0 }, at) == typeinfo)
				{
					functions.push_back(at);
				}
				rest.begin += step.first + 1;
				rest.size -= step.first + 1;
			}
			std::uintptr_t vtable = 0;
			int vtables = 0;
			for (const std::uintptr_t function : functions)
			{
				for (std::size_t offset = 0; offset + 8 <= rdata_range.size; offset += 8)
				{
					std::uintptr_t slot = 0;
					if (!read_guarded(reinterpret_cast<std::uintptr_t>(rdata_range.begin) + offset, &slot, sizeof(slot)))
					{
						break;
					}
					if (slot == function)
					{
						vtable = reinterpret_cast<std::uintptr_t>(rdata_range.begin) + offset;
						++vtables;
					}
				}
			}
			if (vtables != 1)
			{
				*how = vtables ? "more than one vtable" : "no vtable";
				return 0;
			}
			*how = "by class";
			return vtable;
		}

		int index_of(std::uint64_t address)
		{
			for (std::size_t i = 0; i < count; ++i)
			{
				if (table[i].address == address)
				{
					return static_cast<int>(i);
				}
			}
			return -1;
		}

		std::uintptr_t resolve(int index)
		{
			state& s = states[index];
			if (const std::uintptr_t found = s.found.load(std::memory_order_acquire))
			{
				return found;
			}
			const ULONGLONG now = GetTickCount64();
			const ULONGLONG tried = s.tried_at.load(std::memory_order_relaxed);
			if (tried && now - tried < 1000)
			{
				return 0;
			}
			std::uintptr_t head = 0;
			if (table[index].kind == 2)
			{
				const int head_index = index_of(type_list_head_179547);
				head = head_index >= 0 ? resolve(head_index) : 0;
			}
			const std::lock_guard guard(search_lock);
			if (const std::uintptr_t found = s.found.load(std::memory_order_acquire))
			{
				return found;
			}
			read_image();
			s.tried_at = GetTickCount64();
			++s.tries;
			const entry& e = table[index];
			const char* how = "";
			const std::uintptr_t found = !code_range.begin ? 0 : e.kind == 2 ? resolve_class(e, head, &how) : resolve_signature(e, &how);
			s.how = how;
			if (found && (e.kind == 2 || in_code(found) || e.kind == 1))
			{
				s.found.store(found, std::memory_order_release);
				if (found != e.address)
				{
					log::write("game addresses: %s %llx -> %llx (%s)", e.name, static_cast<unsigned long long>(e.address), static_cast<unsigned long long>(found), how);
				}
			}
			return s.found.load(std::memory_order_acquire);
		}
	}

	std::uintptr_t at(std::uintptr_t address_179547)
	{
		const int index = index_of(address_179547);
		if (index < 0)
		{
			const std::lock_guard guard(unknown_lock);
			if (unknown_logged.insert(address_179547).second)
			{
				log::write("game addresses: %llx is not in the table (tools/game_addresses.txt)", static_cast<unsigned long long>(address_179547));
			}
			return 0;
		}
		return resolve(index);
	}

	std::uintptr_t at(std::uintptr_t entry_179547, std::uintptr_t offset)
	{
		const std::uintptr_t base = at(entry_179547);
		return base ? base + offset : 0;
	}

	std::string report()
	{
		std::string text = "addresses: 179547 -> running build";
		int found = 0;
		for (std::size_t i = 0; i < count; ++i)
		{
			const std::uintptr_t address = resolve(static_cast<int>(i));
			found += address ? 1 : 0;
			char line[256];
			std::snprintf(line, sizeof(line), "\n%-32s %llx -> %llx %+lld (%s, %d tries)", table[i].name, static_cast<unsigned long long>(table[i].address),
				static_cast<unsigned long long>(address), address ? static_cast<long long>(address - table[i].address) : 0LL, states[i].how, states[i].tries.load());
			text += line;
		}
		char line[96];
		std::snprintf(line, sizeof(line), "\n%d of %zu found", found, count);
		return text + line;
	}
}
