#include "weapon/reload_sounds.hpp"

#include <windows.h>
#include <mmsystem.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "common/config.hpp"
#include "common/log.hpp"
#include "weapon/pin_sound.hpp"

namespace bfvr::weapon
{
	namespace
	{
		constexpr int rate = 44100;
		constexpr float pi = 3.14159265f;

		std::atomic<bool> enabled{ true };
		std::atomic<float> pin_volume{ 0.35f };
		// PlaySound reads an SND_MEMORY wave while it plays, so a volume change makes a new buffer; old ones are kept.
		std::mutex pin_lock;
		std::vector<std::vector<std::uint8_t>> pin_waves;
		float pin_wave_volume{ -1.0f };
		std::once_flag built;
		constexpr int cue_count = static_cast<int>(cue::count);
		std::vector<std::uint8_t> waves[cue_count];
		std::wstring files[cue_count];

		const char* name_of(cue which)
		{
			switch (which)
			{
			case cue::cloth: return "cloth";
			case cue::magazine_in: return "magazine_in";
			case cue::magazine_out: return "magazine_out";
			case cue::chamber: return "chamber";
			case cue::pin: return "pin";
			case cue::bolt_back: return "bolt_back";
			case cue::bolt_home: return "bolt_home";
			case cue::draw: return "draw";
			case cue::knife: return "knife";
			case cue::count: break;
			}
			return "cloth";
		}

		// Deterministic noise in [-1, 1].
		float noise(std::uint32_t& state)
		{
			state = state * 1664525u + 1013904223u;
			return static_cast<float>(state >> 8) / 8388608.0f - 1.0f;
		}

		// A sharp metallic tick: decaying partials plus a noise transient.
		void tick(std::vector<float>& out, float at, float pitch, float gain, std::uint32_t seed)
		{
			const int start = static_cast<int>(at * rate);
			const int length = rate / 25; // 40 ms
			for (int i = 0; i < length && start + i < static_cast<int>(out.size()); ++i)
			{
				const float t = static_cast<float>(i) / rate;
				const float envelope = std::exp(-t * 180.0f);
				const float tone = std::sin(2.0f * pi * pitch * t) + 0.6f * std::sin(2.0f * pi * pitch * 2.7f * t);
				out[start + i] += gain * envelope * (0.6f * tone + 0.8f * noise(seed) * std::exp(-t * 600.0f));
			}
		}

		// Rustling: low-passed noise under a slow envelope.
		void rustle(std::vector<float>& out, float at, float seconds, float gain, float smoothing, std::uint32_t seed)
		{
			const int start = static_cast<int>(at * rate);
			const int length = static_cast<int>(seconds * rate);
			float low = 0.0f;
			for (int i = 0; i < length && start + i < static_cast<int>(out.size()); ++i)
			{
				const float t = static_cast<float>(i) / length;
				const float envelope = std::sin(pi * t) * (0.7f + 0.3f * std::sin(2.0f * pi * 7.0f * t));
				low += smoothing * (noise(seed) - low);
				out[start + i] += gain * envelope * low;
			}
		}

		// A blade along its sheath: bright noise (the change of the noise, so high frequencies) rising and cut off.
		void scrape(std::vector<float>& out, float at, float seconds, float gain, std::uint32_t seed)
		{
			const int start = static_cast<int>(at * rate);
			const int length = static_cast<int>(seconds * rate);
			float last = 0.0f;
			for (int i = 0; i < length && start + i < static_cast<int>(out.size()); ++i)
			{
				const float t = static_cast<float>(i) / length;
				const float n = noise(seed);
				const float bright = n - last;
				last = n;
				const float envelope = t * t * (1.0f - std::pow(t, 8.0f));
				out[start + i] += gain * envelope * bright * (0.8f + 0.2f * std::sin(2.0f * pi * 31.0f * t));
			}
		}

		// A thin steel ring.
		void ring(std::vector<float>& out, float at, float pitch, float gain)
		{
			const int start = static_cast<int>(at * rate);
			const int length = rate / 3;
			for (int i = 0; i < length && start + i < static_cast<int>(out.size()); ++i)
			{
				const float t = static_cast<float>(i) / rate;
				out[start + i] += gain * std::exp(-t * 14.0f) * (std::sin(2.0f * pi * pitch * t) + 0.4f * std::sin(2.0f * pi * pitch * 2.76f * t));
			}
		}

		std::vector<std::uint8_t> to_wave(const std::vector<float>& samples)
		{
			const std::uint32_t data_bytes = static_cast<std::uint32_t>(samples.size() * 2);
			std::vector<std::uint8_t> wave(44 + data_bytes);
			auto put32 = [&](std::size_t at, std::uint32_t v) { std::memcpy(&wave[at], &v, 4); };
			auto put16 = [&](std::size_t at, std::uint16_t v) { std::memcpy(&wave[at], &v, 2); };
			std::memcpy(&wave[0], "RIFF", 4);
			put32(4, 36 + data_bytes);
			std::memcpy(&wave[8], "WAVEfmt ", 8);
			put32(16, 16);
			put16(20, 1); // PCM
			put16(22, 1); // mono
			put32(24, rate);
			put32(28, rate * 2);
			put16(32, 2);
			put16(34, 16);
			std::memcpy(&wave[36], "data", 4);
			put32(40, data_bytes);
			for (std::size_t i = 0; i < samples.size(); ++i)
			{
				const float s = std::fmax(-1.0f, std::fmin(1.0f, samples[i]));
				const auto v = static_cast<std::int16_t>(std::lround(s * 32000.0f));
				std::memcpy(&wave[44 + i * 2], &v, 2);
			}
			return wave;
		}

		void build()
		{
			std::vector<float> cloth(static_cast<std::size_t>(rate * 0.32f));
			rustle(cloth, 0.0f, 0.30f, 0.9f, 0.08f, 11);
			std::vector<float> in(static_cast<std::size_t>(rate * 0.16f));
			tick(in, 0.0f, 1400.0f, 0.55f, 21);
			tick(in, 0.07f, 2600.0f, 0.75f, 22);
			std::vector<float> out(static_cast<std::size_t>(rate * 0.10f));
			tick(out, 0.0f, 1900.0f, 0.6f, 31);
			std::vector<float> chamber(static_cast<std::size_t>(rate * 0.34f));
			tick(chamber, 0.0f, 1700.0f, 0.5f, 41);
			rustle(chamber, 0.02f, 0.16f, 0.35f, 0.6f, 42); // the bolt sliding back
			tick(chamber, 0.22f, 2300.0f, 0.85f, 43);       // and slamming home
			const std::vector<float> pin = pin_samples(rate, 1.0f); // played scaled by pin_volume (#82)
			// The rack in two parts, for a stroke held at the rear: the slide back and its stop, then home.
			std::vector<float> back(static_cast<std::size_t>(rate * 0.20f));
			tick(back, 0.0f, 1700.0f, 0.4f, 41);
			rustle(back, 0.01f, 0.12f, 0.35f, 0.6f, 42);
			tick(back, 0.12f, 1500.0f, 0.5f, 44);
			std::vector<float> home(static_cast<std::size_t>(rate * 0.12f));
			tick(home, 0.0f, 2300.0f, 0.85f, 43);
			std::vector<float> draw(static_cast<std::size_t>(rate * 0.36f));
			rustle(draw, 0.0f, 0.24f, 0.8f, 0.12f, 51); // leather
			tick(draw, 0.20f, 900.0f, 0.45f, 52);        // the gun clears the holster
			tick(draw, 0.27f, 1300.0f, 0.35f, 53);       // and meets the hand
			std::vector<float> knife(static_cast<std::size_t>(rate * 0.62f));
			scrape(knife, 0.0f, 0.30f, 0.55f, 61);
			ring(knife, 0.29f, 3150.0f, 0.18f);
			const std::vector<float>* sources[cue_count] = { &cloth, &in, &out, &chamber, &pin, &back, &home, &draw, &knife };
			const std::filesystem::path folder = std::filesystem::path(config::ini_path()).parent_path() / "bfvr_sounds";
			for (int i = 0; i < cue_count; ++i)
			{
				waves[i] = to_wave(*sources[i]);
				const std::filesystem::path file = folder / (std::string(name_of(static_cast<cue>(i))) + ".wav");
				std::error_code error;
				if (std::filesystem::exists(file, error))
				{
					files[i] = file.wstring();
					log::write("reload sounds: %s replaces the synthesised %s", file.string().c_str(), name_of(static_cast<cue>(i)));
				}
			}
		}
	}

	void set_sounds(bool on)
	{
		enabled = on;
	}

	void set_pin_volume(float volume)
	{
		pin_volume = std::fmax(0.0f, std::fmin(1.0f, volume));
	}

	bool has_file(cue which)
	{
		std::call_once(built, build);
		const int index = static_cast<int>(which);
		return index >= 0 && index < cue_count && !files[index].empty();
	}

	void play(cue which)
	{
		if (!enabled.load(std::memory_order_relaxed))
		{
			return;
		}
		std::call_once(built, build);
		const int index = static_cast<int>(which);
		if (index < 0 || index >= cue_count)
		{
			return;
		}
		if (!files[index].empty())
		{
			if (which == cue::pin && pin_volume.load(std::memory_order_relaxed) <= 0.0f)
			{
				return; // #82: pin_volume 0 silences the pin, also the game's own (bfvr_sounds\pin.wav)
			}
			PlaySoundW(files[index].c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
			return;
		}
		if (which == cue::bolt_back)
		{
			return; // the synthesised rear stop sounded fake (headset, 2026-11-03): only a supplied WAV plays
		}
		if (which == cue::pin)
		{
			const float volume = pin_volume.load(std::memory_order_relaxed);
			if (volume <= 0.0f)
			{
				return;
			}
			const std::lock_guard guard(pin_lock);
			if (volume != pin_wave_volume)
			{
				pin_waves.push_back(to_wave(pin_samples(rate, volume)));
				pin_wave_volume = volume;
			}
			PlaySoundW(reinterpret_cast<LPCWSTR>(pin_waves.back().data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
			return;
		}
		PlaySoundW(reinterpret_cast<LPCWSTR>(waves[index].data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
	}

	namespace
	{
		std::mutex folder_lock;
		std::map<std::string, std::wstring> folder_files; // "<folder>/<cue>" -> its WAV, empty when there is none

		// bfvr_sounds\<folder>\<cue>.wav, looked up once per folder and cue.
		std::wstring folder_file(cue which, const char* folder)
		{
			if (!folder || !*folder || static_cast<int>(which) < 0 || which >= cue::count)
			{
				return {};
			}
			const std::string key = std::string(folder) + "/" + name_of(which);
			const std::lock_guard guard(folder_lock);
			const auto found = folder_files.find(key);
			if (found != folder_files.end())
			{
				return found->second;
			}
			const std::filesystem::path file = std::filesystem::path(config::ini_path()).parent_path() / "bfvr_sounds" / folder / (std::string(name_of(which)) + ".wav");
			std::error_code error;
			std::wstring path = std::filesystem::exists(file, error) ? file.wstring() : std::wstring();
			if (!path.empty())
			{
				log::write("reload sounds: %s replaces %s for %s", file.string().c_str(), name_of(which), folder);
			}
			folder_files.emplace(key, path);
			return path;
		}
	}

	bool has_file(cue which, const char* folder)
	{
		return !folder_file(which, folder).empty() || has_file(which);
	}

	void play(cue which, const char* folder)
	{
		if (!enabled.load(std::memory_order_relaxed))
		{
			return;
		}
		const std::wstring file = folder_file(which, folder);
		if (!file.empty())
		{
			PlaySoundW(file.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
			return;
		}
		play(which);
	}
}
