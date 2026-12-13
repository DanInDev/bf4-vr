#include "weapon/own_crate.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "common/log.hpp"
#include "common/setting_catalog.hpp"
#include "common/settings_store.hpp"
#include "weapon/armory.hpp"
#include "weapon/crate_guns.hpp"
#include "weapon/sight_state.hpp"
#include "weapon/server_soldier.hpp"
#include "core/game_addresses.hpp"

namespace bfvr::weapon
{
#if defined(_M_X64)
	namespace
	{
		// BF4 179547 (re/notes/weapon.md "Own crate", re/symbols/bf4-179547.md).
		constexpr std::uintptr_t server_soldier_vtable_179547 = 0x141E67BA0;
		std::uintptr_t server_soldier_vtable() { return ::bfvr::game::at(static_cast<std::uintptr_t>(server_soldier_vtable_179547)); }
		constexpr int customize_slot = 100; // ServerSoldierEntity: apply a CustomizeSoldierData ({soldier, player, data, 0})
		constexpr std::uintptr_t customize_function_179547 = 0x140FC0F30;
		std::uintptr_t customize_function() { return ::bfvr::game::at(static_cast<std::uintptr_t>(customize_function_179547)); }
		constexpr std::uint8_t customize_prologue[] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xDA, 0xE8 };
		constexpr std::uintptr_t unlock_asset_vtable_179547 = 0x141E76F40;
		std::uintptr_t unlock_asset_vtable() { return ::bfvr::game::at(static_cast<std::uintptr_t>(unlock_asset_vtable_179547)); }       // SoldierWeaponUnlockAsset
		// Attachments (optics, grips, barrels: U_<gun>_<part>) are BFUnlockAssets: getType 0x141A36B70 is
		// lea rax,[0x142BE3090] (typeinfo BFUnlockAsset); ret, and slot 0 of this vtable points at it (2026-11-19, #137).
		constexpr std::uintptr_t attachment_asset_vtable_179547 = 0x141C46540;
		std::uintptr_t attachment_asset_vtable() { return ::bfvr::game::at(static_cast<std::uintptr_t>(attachment_asset_vtable_179547)); }
		// UnlockAsset, the base class of BFUnlockAsset: most grips, barrels and some optics are plain UnlockAssets
		// (2026-12-13: the UMP-45's RX01, heavy barrel and angled grip), so a search of BFUnlockAsset alone never found a grip.
		constexpr std::uintptr_t kit_attachment_vtable_179547 = 0x141D98A50;
		std::uintptr_t kit_attachment_vtable() { return ::bfvr::game::at(static_cast<std::uintptr_t>(kit_attachment_vtable_179547)); }
		constexpr std::size_t max_attachments = 8;
		constexpr std::uintptr_t customize_data_vtable_179547 = 0x141E77120;
		std::uintptr_t customize_data_vtable() { return ::bfvr::game::at(static_cast<std::uintptr_t>(customize_data_vtable_179547)); }     // CustomizeSoldierData (live instances)
		constexpr std::size_t customize_data_size = 0x58;
		constexpr std::uintptr_t soldier_player = 0x240;                  // ServerSoldierEntity -> its player

		template <typename T>
		bool read(std::uintptr_t address, T& value)
		{
			SIZE_T done = 0;
			return address && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), &value, sizeof(value), &done) && done == sizeof(value);
		}

		bool read_text(std::uintptr_t pointer_at, char (&text)[96])
		{
			std::uintptr_t text_address{};
			if (!read(pointer_at, text_address) || !read(text_address, text))
			{
				return false;
			}
			text[sizeof(text) - 1] = 0;
			return true;
		}

		// One pass over committed private read/write memory for objects with this vtable; the callback says stop.
		template <typename F>
		void scan_heap(std::uintptr_t vtable, F&& keep_going, std::uintptr_t also = 0)
		{
			std::vector<std::uintptr_t> chunk(1 << 17);
			MEMORY_BASIC_INFORMATION region{};
			for (std::uintptr_t at = 0x10000; VirtualQuery(reinterpret_cast<LPCVOID>(at), &region, sizeof(region)) == sizeof(region);
				at = reinterpret_cast<std::uintptr_t>(region.BaseAddress) + region.RegionSize)
			{
				if (region.State != MEM_COMMIT || region.Type != MEM_PRIVATE || !(region.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) || (region.Protect & PAGE_GUARD))
				{
					continue;
				}
				const auto base = reinterpret_cast<std::uintptr_t>(region.BaseAddress);
				for (std::size_t offset = 0; offset < region.RegionSize; offset += chunk.size() * sizeof(std::uintptr_t))
				{
					const std::size_t bytes = (std::min)(chunk.size() * sizeof(std::uintptr_t), region.RegionSize - offset);
					SIZE_T done = 0;
					if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(base + offset), chunk.data(), bytes, &done))
					{
						break;
					}
					for (std::size_t i = 0; i < done / sizeof(std::uintptr_t); ++i)
					{
						if ((chunk[i] == vtable || (also && chunk[i] == also)) && !keep_going(base + offset + i * sizeof(std::uintptr_t)))
						{
							return;
						}
					}
				}
			}
		}

		std::uintptr_t find_unlock_asset(const std::string& debug_id, std::uintptr_t vtable = unlock_asset_vtable())
		{
			std::uintptr_t found{};
			scan_heap(vtable, [&](std::uintptr_t asset) {
				char id[96]{};
				if (read_text(asset + 0x20, id) && debug_id == id)
				{
					found = asset;
					return false;
				}
				return true;
			});
			return found;
		}

		// A Frostbite array at `at` in our block: the pointer is to element 0, the count sits in the 4 bytes before it.
		std::uintptr_t make_array(std::uint8_t* at, const void* elements, std::uint32_t count, std::size_t element_size)
		{
			std::memcpy(at - 4, &count, sizeof(count));
			if (count)
			{
				std::memcpy(at, elements, count * element_size);
			}
			return reinterpret_cast<std::uintptr_t>(at);
		}

		struct give_call
		{
			std::uintptr_t asset{};
			std::vector<std::uintptr_t> attachments; // BFUnlockAssets put in the weapon's UnlockAssets
			std::uint32_t slot{};
			std::uintptr_t data_template{};
			bool done{};
			std::string result;
			bool owned{}; // queued by the panel: the game thread deletes it
		};
		std::mutex lock;
		std::vector<give_call*> queue;
		std::atomic<int> pending{};
		crate::change_watch slot_watch[2];
		// The gun in hand (sight_state's unlock name), read twice a second on the game thread: "keep" with attachments
		// gives it again with them, and the panel's attachment rows offer what it has.
		std::mutex hand_lock;
		std::string gun_in_hand;
		std::uint64_t hand_read_at{};

		std::string hand_gun()
		{
			const std::lock_guard guard(hand_lock);
			return gun_in_hand;
		}

		bool armory_filter(std::string_view setting, std::string_view value, const settings::registry& store)
		{
			const std::string_view row = armory::gun_row_of(setting);
			return row.empty() || armory::choice_allowed(setting, value, store.text(row, "keep"), hand_gun());
		}

		// Finds each attachment unlock by its id in one heap pass; the ids not found come back in missing.
		std::vector<std::uintptr_t> find_attachments(const std::vector<std::string>& ids, std::string& missing)
		{
			std::vector<std::uintptr_t> found(ids.size());
			std::size_t left = ids.size();
			if (left)
			{
				scan_heap(attachment_asset_vtable(), [&](std::uintptr_t asset) {
					char id[96]{};
					if (read_text(asset + 0x20, id))
					{
						for (std::size_t i = 0; i < ids.size(); ++i)
						{
							if (!found[i] && ids[i] == id)
							{
								found[i] = asset;
								--left;
							}
						}
					}
					return left > 0;
				}, kit_attachment_vtable());
			}
			std::vector<std::uintptr_t> assets;
			for (std::size_t i = 0; i < ids.size(); ++i)
			{
				if (found[i])
				{
					assets.push_back(found[i]);
				}
				else
				{
					missing += " " + ids[i];
				}
			}
			return assets;
		}

		bool verified()
		{
			std::uintptr_t slot_function{};
			std::uint8_t bytes[sizeof(customize_prologue)]{};
			return read(server_soldier_vtable() + customize_slot * sizeof(std::uintptr_t), slot_function) && slot_function == customize_function()
				&& read(customize_function(), bytes) && std::memcmp(bytes, customize_prologue, sizeof(bytes)) == 0;
		}

		DWORD call_customize(std::uintptr_t soldier, void* arguments)
		{
			__try
			{
				reinterpret_cast<void(__fastcall*)(void*, void*)>(customize_function())(reinterpret_cast<void*>(soldier), arguments);
				return 0;
			}
			__except (EXCEPTION_EXECUTE_HANDLER)
			{
				return GetExceptionCode();
			}
		}

		std::string give(const give_call& call)
		{
			const std::uintptr_t soldier = player_server_soldier();
			std::uintptr_t vtable{}, player{};
			if (!soldier || !read(soldier, vtable) || vtable != server_soldier_vtable() || !read(soldier + soldier_player, player) || !player)
			{
				return "error: no player soldier";
			}
			// The data: a copy of a live CustomizeSoldierData (its header as the engine made it), with our gun.
			std::uint8_t data_bytes[customize_data_size]{};
			if (!read(call.data_template, data_bytes))
			{
				return "error: template unreadable";
			}
			// One 4 KB page per pick, never freed on purpose: the engine may keep pointers to the data (the soldier's
			// kit for a respawn), and a pick is a rare, deliberate act. Layout: empty array +0x10, weapons +0x40,
			// data +0x100.
			auto* block = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
			if (!block)
			{
				return "error: allocation";
			}
			const std::uintptr_t empty = make_array(block + 0x10, nullptr, 0, 8);
			// UnlockWeaponAndSlot +0x18 UnlockAssets (typeinfo): the gun's attachments, at +0x80 (up to 8 pointers).
			const std::uintptr_t attachments = call.attachments.empty() ? empty
				: make_array(block + 0x80, call.attachments.data(), static_cast<std::uint32_t>((std::min)(call.attachments.size(), max_attachments)), 8);
			struct unlock_weapon_and_slot
			{
				std::uintptr_t weapon;
				std::uint32_t slot;
				std::uint32_t pad;
				std::uintptr_t customization_unlocks;
				std::uintptr_t unlocks;
			} entry{ call.asset, call.slot, 0, empty, attachments };
			static_assert(sizeof(unlock_weapon_and_slot) == 32);
			const std::uintptr_t weapons = make_array(block + 0x40, &entry, 1, sizeof(entry));
			std::uint8_t* const data = block + 0x100;
			std::memcpy(data, data_bytes, customize_data_size);
			const std::uint32_t header = 0xB1000000u | 0x1000u; // the asset flags with a count no release brings to 0
			std::memcpy(data + 8, &header, 4);
			std::memcpy(data + 0x18, &empty, 8);   // VisualGroups
			std::memcpy(data + 0x20, &empty, 8);   // Unlocks
			const float no_override = -1.0f;
			std::memcpy(data + 0x28, &no_override, 4); // OverrideMaxHealth
			std::memcpy(data + 0x2C, &no_override, 4); // OverrideCriticalHealthThreshold
			data[0x30] = 0;                        // RestoreToOriginalVisualState
			data[0x31] = 0;                        // ClearVisualState
			std::memcpy(data + 0x38, &weapons, 8); // Weapons
			std::memcpy(data + 0x40, &call.slot, 4); // ActiveSlot: the new gun in hand
			std::memset(data + 0x48, 0, 8);        // DeathPickup
			data[0x50] = 0;                        // KeepCurrentActiveSlot
			data[0x51] = 0;                        // RemoveAllExistingWeapons
			data[0x52] = 0;                        // DisableDeathPickup
			struct
			{
				std::uintptr_t soldier;
				std::uintptr_t player;
				std::uintptr_t data;
				std::uint64_t flag;
			} arguments{ soldier, player, reinterpret_cast<std::uintptr_t>(data), 0 };
			const DWORD code = call_customize(soldier, &arguments);
			char text[200];
			if (code)
			{
				std::snprintf(text, sizeof(text), "error: exception %08lx in the customization", code);
			}
			else
			{
				std::snprintf(text, sizeof(text), "ok: asset %llx to slot %u on soldier %llx (player %llx), data %p", static_cast<unsigned long long>(call.asset),
					call.slot, static_cast<unsigned long long>(soldier), static_cast<unsigned long long>(player), static_cast<void*>(data));
			}
			log::write("own crate: %s", text);
			return text;
		}
	}

	namespace
	{
		// The heap scans (any thread): the gun's asset and a CustomizeSoldierData to copy. Empty when ready.
		std::string prepare(give_call& call, const std::string& id)
		{
			if (!verified())
			{
				return "error: ServerSoldierEntity slot 100 does not match build 179547";
			}
			call.asset = find_unlock_asset(id);
			if (!call.asset)
			{
				return "error: no SoldierWeaponUnlockAsset with id " + id;
			}
			// A level asset (header 0xB1000003/4), not the class's prototype (0x01000001, 2026-11-16): the copy is
			// reference counted at +0x08 and the prototype's count let a release free our copy mid-call.
			scan_heap(customize_data_vtable(), [&](std::uintptr_t data) {
				std::uint32_t header{};
				if (read(data + 8, header) && (header >> 24) == 0xB1)
				{
					call.data_template = data;
					return false;
				}
				return true;
			});
			return call.data_template ? std::string() : "error: no CustomizeSoldierData in memory to copy";
		}

		// False when it cannot run now (no player soldier): the caller offers the pick again later.
		bool give_later(std::string id, std::uint32_t slot, std::vector<std::string> attachment_ids = {})
		{
			if (!player_server_soldier())
			{
				log::write("own crate: %s for slot %u waits (no player soldier yet)", id.c_str(), slot);
				return false;
			}
			++pending;
			std::thread([id, slot, attachment_ids] {
				auto* call = new give_call;
				call->slot = slot;
				call->owned = true;
				std::string error = prepare(*call, id);
				if (error.empty())
				{
					std::string missing;
					call->attachments = find_attachments(attachment_ids, missing);
					if (!missing.empty())
					{
						log::write("own crate: %s: attachments not in memory, given without them:%s", id.c_str(), missing.c_str());
					}
				}
				if (!error.empty())
				{
					log::write("own crate: %s for slot %u: %s", id.c_str(), slot, error.c_str());
					delete call;
					--pending;
					return;
				}
				log::write("own crate: %s for slot %u queued with %zu attachment(s)", id.c_str(), slot, call->attachments.size());
				const std::lock_guard guard(lock);
				queue.push_back(call);
			}).detach();
			return true;
		}
	}

	void own_crate_settings(const settings::registry& store)
	{
		static constexpr const char* rows[2][5] = {
			{ "crate_primary", "crate_primary_scope", "crate_primary_magnifier", "crate_primary_accessory", "crate_primary_grip" },
			{ "crate_secondary", "crate_secondary_scope", "crate_secondary_magnifier", "crate_secondary_accessory", "crate_secondary_grip" },
		};
		const std::uint64_t now = GetTickCount64();
		for (std::uint32_t slot = 0; slot < 2; ++slot)
		{
			const std::string gun = store.text(rows[slot][0], "keep");
			const std::string scope = store.text(rows[slot][1], "none");
			const std::string magnifier = store.text(rows[slot][2], "none");
			const std::string accessory = store.text(rows[slot][3], "none");
			const std::string grip = store.text(rows[slot][4], "none");
			const bool bare = scope == "none" && magnifier == "none" && accessory == "none" && grip == "none";
			// One value per slot: a new gun or any attachment row starts the give once all of them have settled.
			const std::string pick = gun == "keep" && bare ? std::string("keep") : gun + "|" + scope + "|" + magnifier + "|" + accessory + "|" + grip;
			if (slot_watch[slot].update(pick, now, pending.load() > 0).empty())
			{
				continue;
			}
			const std::string target = gun == "keep" ? hand_gun() : gun;
			if (target.empty())
			{
				log::write("own crate: attachments for slot %u, but no gun in hand to fit them to", slot);
				continue;
			}
			if (!give_later(target, slot, armory::kit(target, scope, magnifier, accessory, grip)))
			{
				slot_watch[slot].retry(now);
			}
		}
	}

	std::string give_gun_pipe_command(const std::string& argument)
	{
		std::istringstream words(argument);
		std::string id;
		unsigned slot = 0;
		// The slot is optional only when nothing follows: "givegun U_X U_X_Optic" would read no slot and drop the optic.
		std::string slot_text;
		if (!(words >> id))
		{
			return "error: usage: givegun <debug id, e.g. U_M416> [slot 0..9] [attachment ids, e.g. U_SteyrAug_Magnifier ...]";
		}
		if (words >> slot_text)
		{
			char* end = nullptr;
			const unsigned long parsed = std::strtoul(slot_text.c_str(), &end, 10);
			if (end == slot_text.c_str() || *end || parsed > 9)
			{
				return "error: the slot (0..9) comes before the attachments: givegun <debug id> <slot> [attachment ids ...]";
			}
			slot = static_cast<unsigned>(parsed);
		}
		give_call call;
		call.slot = slot;
		if (const std::string error = prepare(call, id); !error.empty())
		{
			return error;
		}
		std::string missing;
		std::vector<std::string> wanted;
		for (std::string part; words >> part && wanted.size() < max_attachments;)
		{
			wanted.push_back(part);
		}
		call.attachments = find_attachments(wanted, missing);
		if (!missing.empty())
		{
			return "error: no attachment named" + missing + " (pipe unlockfind <text> lists them)";
		}
		{
			const std::lock_guard guard(lock);
			queue.push_back(&call);
		}
		for (int waited = 0; waited < 400; ++waited)
		{
			{
				const std::lock_guard guard(lock);
				if (call.done)
				{
					return call.result;
				}
			}
			Sleep(5);
		}
		const std::lock_guard guard(lock);
		std::erase(queue, &call);
		return call.done ? call.result : "error: the game thread did not run it within 2 s";
	}

	std::string unlock_find_pipe_command(const std::string& text)
	{
		if (text.size() < 3)
		{
			return "error: usage: unlockfind <part of a name, e.g. SteyrAug> (lists attachment unlocks)";
		}
		std::string out;
		int found = 0;
		scan_heap(attachment_asset_vtable(), [&](std::uintptr_t asset) {
			char id[96]{};
			if (read_text(asset + 0x20, id) && std::strstr(id, text.c_str()) && out.find(std::string(id) + "\n") == std::string::npos)
			{
				out += std::string(id) + "\n";
				++found;
			}
			return found < 200;
		}, kit_attachment_vtable());
		return out.empty() ? "unlockfind: none for " + text : out + std::to_string(found) + " attachment unlocks";
	}

	void own_crate_on_game_thread()
	{
		// Every frame (settings are applied only when they change, and a pick must settle first).
		static bool filter_set = false;
		if (!filter_set)
		{
			settings::set_choice_filter(&armory_filter);
			filter_set = true;
		}
		if (const std::uint64_t now = GetTickCount64(); now - hand_read_at >= 500)
		{
			hand_read_at = now;
			const sight_state sight = read_sight_state();
			const std::lock_guard guard(hand_lock);
			gun_in_hand = sight.valid ? sight.weapon : "";
		}
		own_crate_settings(settings::global());
		const std::lock_guard guard(lock);
		for (give_call* call : queue)
		{
			call->result = give(*call);
			call->done = true;
			if (call->owned)
			{
				delete call;
				--pending;
			}
		}
		queue.clear();
	}
#else
	void own_crate_settings(const settings::registry&) {}
	std::string give_gun_pipe_command(const std::string&) { return "error: x64 only"; }
	std::string unlock_find_pipe_command(const std::string&) { return "error: x64 only"; }
	void own_crate_on_game_thread() {}
#endif
}
