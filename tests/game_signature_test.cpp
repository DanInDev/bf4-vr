// Checks the byte signatures (src/core/game_signature): parsing, wildcards, uniqueness, the block's edges, and every
// generated signature in src/core/game_signatures.inc parsing with a fixed anchor.
#include <cstdio>
#include <cstring>

#include "core/game_signature.hpp"

using namespace bfvr::game;

namespace
{
	int failures = 0;

	void expect(bool condition, const char* what)
	{
		if (!condition)
		{
			std::printf("FAIL: %s\n", what);
			++failures;
		}
	}

	struct generated
	{
		const char* name;
		int kind;
		unsigned long long address;
		const char* text;
		long long delta;
		int disp_at;
		int ins_end;
		unsigned long long site;
	};
	constexpr generated table[] = {
#include "core/game_signatures.inc"
	};
}

int main()
{
	{
		const signature sig = parse_signature("48 8B ?? C3");
		expect(sig.bytes.size() == 4, "four bytes parsed");
		expect(sig.fixed[0] && sig.fixed[1] && !sig.fixed[2] && sig.fixed[3], "?? is a wildcard");
		expect(sig.anchor_at == 0 && sig.anchor_length == 2, "the anchor is the longest fixed run");
	}
	expect(parse_signature("48 8G").empty(), "a bad digit is refused");
	expect(parse_signature("?? ??").empty(), "a signature of wildcards only is refused");
	expect(parse_signature("48 8").empty(), "half a byte is refused");
	{
		const std::uint8_t block[] = { 0x90, 0x48, 0x8B, 0x05, 0xC3, 0x90, 0x48, 0x8B, 0x77, 0xC3, 0x48 };
		const signature sig = parse_signature("48 8B ?? C3");
		const auto found = find_signature(block, sizeof(block), sig, 4);
		expect(found.size() == 2 && found[0] == 1 && found[1] == 6, "both places found, the wildcard taking any byte");
		expect(find_signature(block, sizeof(block), sig, 1).size() == 1, "the limit stops the search");
		expect(find_signature(block, sizeof(block), parse_signature("48 8B ?? C3 90"), 4).size() == 1, "a longer signature is unique");
		expect(find_signature(block, sizeof(block), parse_signature("C3 48 ?? ??"), 4).empty(), "no match past the block's end");
		expect(matches_at(block + 6, sig) && !matches_at(block + 2, sig), "a match checked in place");
	}
	{
		const std::uint8_t block[] = { 0x11, 0x22, 0x33, 0x44 };
		expect(find_signature(block, sizeof(block), parse_signature("?? 22 33 ??"), 4).size() == 1, "an anchor inside the signature");
		expect(find_signature(block, sizeof(block), parse_signature("?? 11 22"), 4).empty(), "a wildcard before the block's start is not matched");
	}
	int parsed = 0;
	for (const generated& entry : table)
	{
		if (entry.kind == 2)
		{
			continue;
		}
		const signature sig = parse_signature(entry.text);
		if (sig.empty() || sig.anchor_length < 2)
		{
			std::printf("FAIL: generated signature %s does not parse\n", entry.name);
			++failures;
		}
		if (entry.kind == 1 && (entry.disp_at < 0 || entry.ins_end <= entry.disp_at || static_cast<std::size_t>(entry.ins_end) > sig.bytes.size()))
		{
			std::printf("FAIL: generated signature %s has no operand to read\n", entry.name);
			++failures;
		}
		++parsed;
	}
	expect(parsed > 40, "the generated table is there");
	if (failures == 0)
	{
		std::printf("game_signature: all checks passed (%d generated signatures)\n", parsed);
	}
	return failures == 0 ? 0 : 1;
}
