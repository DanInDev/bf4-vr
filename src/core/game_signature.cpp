#include "core/game_signature.hpp"

#include <cstring>

namespace bfvr::game
{
	namespace
	{
		int hex_digit(char c)
		{
			if (c >= '0' && c <= '9') return c - '0';
			if (c >= 'a' && c <= 'f') return c - 'a' + 10;
			if (c >= 'A' && c <= 'F') return c - 'A' + 10;
			return -1;
		}
	}

	signature parse_signature(std::string_view text)
	{
		signature sig;
		std::size_t i = 0;
		while (i < text.size())
		{
			if (text[i] == ' ')
			{
				++i;
				continue;
			}
			if (i + 1 >= text.size())
			{
				return {};
			}
			if (text[i] == '?' && text[i + 1] == '?')
			{
				sig.bytes.push_back(0);
				sig.fixed.push_back(false);
			}
			else
			{
				const int high = hex_digit(text[i]), low = hex_digit(text[i + 1]);
				if (high < 0 || low < 0)
				{
					return {};
				}
				sig.bytes.push_back(static_cast<std::uint8_t>(high * 16 + low));
				sig.fixed.push_back(true);
			}
			i += 2;
		}
		std::size_t run = 0, start = 0;
		for (std::size_t k = 0; k <= sig.bytes.size(); ++k)
		{
			if (k < sig.bytes.size() && sig.fixed[k])
			{
				if (run == 0)
				{
					start = k;
				}
				if (++run > sig.anchor_length)
				{
					sig.anchor_length = run;
					sig.anchor_at = start;
				}
			}
			else
			{
				run = 0;
			}
		}
		if (sig.anchor_length == 0)
		{
			return {};
		}
		return sig;
	}

	bool matches_at(const std::uint8_t* at, const signature& sig)
	{
		for (std::size_t k = 0; k < sig.bytes.size(); ++k)
		{
			if (sig.fixed[k] && at[k] != sig.bytes[k])
			{
				return false;
			}
		}
		return true;
	}

	std::vector<std::size_t> find_signature(const std::uint8_t* begin, std::size_t size, const signature& sig, std::size_t limit)
	{
		std::vector<std::size_t> found;
		if (sig.empty() || size < sig.bytes.size())
		{
			return found;
		}
		const std::uint8_t* const anchor = sig.bytes.data() + sig.anchor_at;
		const std::uint8_t first = anchor[0];
		// The anchor may start at most this far into the block for the whole signature to fit.
		const std::size_t last = size - sig.bytes.size() + sig.anchor_at;
		std::size_t at = sig.anchor_at;
		while (at <= last)
		{
			const void* hit = std::memchr(begin + at, first, last - at + 1);
			if (!hit)
			{
				break;
			}
			at = static_cast<std::size_t>(static_cast<const std::uint8_t*>(hit) - begin);
			if (std::memcmp(begin + at, anchor, sig.anchor_length) == 0 && matches_at(begin + at - sig.anchor_at, sig))
			{
				found.push_back(at - sig.anchor_at);
				if (found.size() >= limit)
				{
					break;
				}
			}
			++at;
		}
		return found;
	}
}
