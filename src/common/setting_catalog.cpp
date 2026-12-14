#include "common/setting_catalog.hpp"

#include <atomic>

#include "common/settings.hpp"
#include "input/button_map.hpp"
#include "weapon/armory.hpp"
#include "weapon/crate_guns.hpp"

namespace bfvr::settings
{
	namespace
	{
		std::atomic<choice_filter> filter{};

		constexpr std::string_view pages[] = { "Start-up", "Display", "Body", "Weapon", "HUD", "Controls", "Sound", "Skeleton", "Advanced" };

		// Settings no page shows (owner 2026-12-04): always on (the start-up VR switches, the optic plumbing) or not working
		// well enough to offer (the stream view). Their ini lines still work.
		constexpr std::string_view hidden[] = { "theater", "stereo", "stereo_first_person", "gamepad", "hud_layer", "stream_view", "stream_fov", "stream_smoothing", "stream_hud", "eyepiece_finder", "eyepiece_glass", "gun_depth_clamp", "scope_reticle_capture", "scope_vision", "scope_exposure_guard", "eye_late_readback" };

		constexpr presentation entries[] = {
			// Start-up: read when the game starts; the launcher shows them, the in-VR panel cannot change them. VR, 3D, the
			// gun on the aim, the controllers as the pad and the HUD layer are always on (owner 2026-12-04): hidden below.
			{ "xr_runtime", "Start-up", "When the game starts", "VR runtime", "Auto: SteamVR when it is running", "auto=Auto|steamvr=SteamVR|system=Windows", false, true },
			// Display (owner 2026-12-04): what the headset shows: picture, scale, comfort, cutscenes.
			{ "foveation", "Display", "Picture", "Low-spec vignette", "Weaker PCs: blurrier view edges, more frame rate (NVIDIA)", "off=Off|light=Light|medium=Medium|strong=Strong" },
			{ "view_crop_h", "Display", "Picture", "Rendered width", "Part of the lens that is drawn", "" },
			{ "view_crop_v", "Display", "Picture", "Rendered height", "Part of the lens that is drawn", "" },
			{ "view_crop_bottom", "Display", "Picture", "Trim the bottom edge", "Degrees cut off for a sharper picture", "" },
			{ "lens_flares", "Display", "Picture", "Lens flares", "The camera's haze and streaks round the sun and lights", "" },
			{ "ipd_scale", "Display", "Scale", "World scale", "1 = your own eye distance", "" },
			{ "vignette", "Display", "Comfort", "Comfort vignette", "Darkens the edges when the game moves you", "off=Off|turning=Turning|moving=Moving|both=Both" },
			{ "vignette_strength", "Display", "Comfort", "Vignette strength", "How far it closes in", "" },
			{ "stereo_hold_ms", "Display", "Comfort", "Bridge tracking gaps", "ms the 3D view holds when tracking drops; 0 = flat screen", "" },
			{ "cutscene_view", "Display", "Cutscenes", "Cutscenes", "A flat screen, or look around in 3D", "screen=Flat screen|look=Look around" },
			{ "cutscene_hands", "Display", "Cutscenes", "Hands in cutscenes", "The game's animation, or your controllers", "game=The game's|controllers=Controllers" },

			// Body
			{ "body_calibration", "Body", "Calibration", "Body calibration", "T-pose, both triggers, after a level loads", "first=Until done|always=Every level|off=Off" },
			{ "body_height", "Body", "Calibration", "Your height", "Metres; 0 asks again at the next level", "" },
			{ "extra_height", "Body", "Calibration", "Extra height", "cm above the soldier's eye; 12 = the squad's height", "" },
			{ "body_calibrate_now", "Body", "Calibration", "Calibrate now", "Stand in a T and hold both triggers", "" },
			{ "body_span", "Body", "Calibration", "Your arm span", "Grip to grip, metres (measured)", "" },
			{ "soldier_radius", "Body", "Body", "Room to the walls", "Metres; 0 = the game's 0.35. From the next spawn", "" },
			{ "shoulder_width", "Body", "Size", "Shoulder width", "Metres added on each side", "", true },
			{ "shoulder_drop", "Body", "Size", "Shoulders below the eyes", "Metres; 0 = from your height", "", true },
			{ "shoulder_back", "Body", "Size", "Shoulders back", "Metres; + towards you, - forward", "", true },
			{ "chest_depth", "Body", "Size", "Chest pouches in front", "Metres from the eyes; 0 = from your height", "", true },
			{ "hip_drop", "Body", "Size", "Hip holsters below the eyes", "Metres; 0 = from your height", "", true },
			{ "arm_length", "Body", "Size", "Arm length", "Longer arms reach further", "", true },
			{ "gun_hand_pose", "Body", "Hands", "Gun hand without a gun", "Grenade, C4 detonator, the gun in the other hand", "neutral=As you hold the controller|animated=Animated (research)", true },
			{ "off_hand_pose", "Body", "Hands", "Free hand pose", "Animated turns the hand with the game's rifle pose", "neutral=As you hold the controller|animated=Animated (research)", true },
			{ "rack_grip", "Body", "Hands", "Charging handle grip", "Fist: over or under, by where you grab", "fist=Fist|auto=Pinch or hook|pinch=Pinch|hook=Hook", true },
			{ "empty_hand_turn", "Body", "Hands", "Empty hands: wrist turn", "Degrees the thumbs turn in, no weapon out", "", true },
			{ "empty_hand_yaw", "Body", "Hands", "Empty hands: turn sideways", "Degrees the fronts turn in, towards each other", "", true },
			{ "empty_hand_pitch", "Body", "Hands", "Empty hands: tilt", "Degrees the fronts tilt up (- down)", "", true },
			{ "forearm_twist", "Body", "Hands", "Forearm twist", "Share of a wrist turn spread along the forearm", "", true },
			// #151: what is drawn on your body; changes show live on the chest.
			{ "slot_models_ahead", "Body", "Items on your body", "Grenade and knife off the chest", "Metres ahead of their grab spots", "", true },
			{ "knife_holster_right", "Body", "Items on your body", "Knife: right", "cm (- left)", "", true },
			{ "knife_holster_up", "Body", "Items on your body", "Knife: up", "cm (- down)", "", true },
			{ "knife_holster_forward", "Body", "Items on your body", "Knife: forward", "cm (- towards you)", "", true },
			{ "knife_holster_turn", "Body", "Items on your body", "Knife: turn", "Degrees about the blade: 90 edge left", "", true },
			{ "knife_holster_tilt", "Body", "Items on your body", "Knife: tip", "Degrees, + handle towards you", "", true },
			{ "knife_holster_lean", "Body", "Items on your body", "Knife: lean", "Degrees sideways", "", true },
			{ "grenade_pouch_right", "Body", "Items on your body", "Grenade: right", "cm (- left)", "", true },
			{ "grenade_pouch_up", "Body", "Items on your body", "Grenade: up", "cm (- down)", "", true },
			{ "grenade_pouch_forward", "Body", "Items on your body", "Grenade: forward", "cm (- towards you)", "", true },
			{ "grenade_pouch_turn", "Body", "Items on your body", "Grenade: turn", "Degrees about the vertical", "", true },
			{ "shoulder_reach", "Body", "Arms", "Shoulder reach", "Metres a shoulder moves towards a far hand", "", true },
			{ "arm_stretch", "Body", "Arms", "Arm stretch", "Extra length for a hand still out of reach", "", true },
			{ "shoulder_offset", "Body", "Arms", "Shoulder offset", "Shoulders relative to the head, metres", "", true },

			// Weapon
			{ "hip_accuracy", "Weapon", "Aiming", "Hip-fire accuracy", "1 = as accurate as aiming, 0 = the game's", "" },
			{ "aim", "Weapon", "Aiming", "Aim with", "Research: the gun hand, or the view", "controller=Controller|head=Head", true },
			{ "gun_pose", "Weapon", "Aiming", "Gun pose", "Research: on the controller ray, or the game's", "aim=On the ray|animated=Animated", true },
			{ "aim_convergence","Weapon", "Aiming", "Aim convergence", "Metres where shots meet the barrel line", "", true },
			{ "scope_zoom", "Weapon", "Aiming", "Scope zoom", "Times the game's own magnification", "", true },
			{ "sight_lens_cone", "Weapon", "Aiming", "Clear lens angle", "Degrees off the sight line the lens stays clear", "", true },
			{ "scope_eye_box", "Weapon", "Aiming", "Scope eye box", "the optic's exit pupil, cm: larger is more forgiving", "", true },
			{ "sight_lens_fov", "Weapon", "Aiming", "Reticle size", "Aiming view it is sized for (0 = the optic's own)", "", true },
			{ "sight_lens_brightness", "Weapon", "Aiming", "Reticle brightness", "", "", true },
			{ "sight_lens_min_size", "Weapon", "Aiming", "Smallest red dot", "Degrees: a tiny dot is drawn this large (0 = true size)", "", true },
			{ "reload", "Weapon", "Reloading", "Reload", "Magazines by hand, or the game's button", "physical=By hand|button=Button" },
			{ "physical_reload_all", "Weapon", "Reloading", "Hand reload for every gun", "Off: belt-fed LMGs and the revolver reload the game's way", "" },
			{ "revolver_by_hand", "Weapon", "Reloading", "Revolver by hand", "Off: the revolver reloads the game's way (B)", "" },
			{ "belts_by_hand", "Weapon", "Reloading", "Machine-gun belts by hand", "Off: belt-fed guns reload the game's way (B)", "" },
			{ "shells_by_hand", "Weapon", "Reloading", "Shotgun shells by hand", "Off: shotguns reload the game's way (B)", "" },
			{ "manual_cycle", "Weapon", "Reloading", "Bolt and pump by hand", "Work the bolt or pump after each shot", "" },
			{ "magazine_palming", "Weapon", "Reloading", "Palming (AR)", "Catch the old magazine beside the new one", "" },
			{ "drop_discards_ammo", "Weapon", "Reloading", "Dropped magazines lose rounds", "Off: they go back to the reserve", "" },
			{ "reload_sounds", "Sound", "Weapon sounds", "Reload sounds", "Magazines, bolt, pouch and pin", "" },
			{ "magazine_reach", "Weapon", "Reloading", "Magazine pouch reach", "Metres around the belly and the off-side hip", "", true },
			{ "grenade_throw_scale", "Weapon", "Grenades and gadgets", "Throw strength", "Launch speed times your hand speed", "" },
			{ "pin_volume", "Sound", "Weapon sounds", "Pin pull volume", "0 silent, 1 full", "" },
			// Owner 2026-12-14: the magnified picture's disc placed by hand on the sight in hand; the numbers go into the catalog.
			{ "optic_picture_right", "Weapon", "Sight picture (tuning)", "Picture right", "cm; - left. For the magnified sight in hand", "" },
			{ "optic_picture_up", "Weapon", "Sight picture (tuning)", "Picture up", "cm; - down", "" },
			{ "optic_picture_forward", "Weapon", "Sight picture (tuning)", "Picture forward", "cm along the barrel; - towards you", "" },
			{ "optic_picture_size", "Weapon", "Sight picture (tuning)", "Picture size", "Times its radius; 1 = as measured", "" },
			// Owner 2026-12-14: hear each sound to compare the mod's with the game's own (the gun in hand's); stepping plays it.
			{ "sound_test", "Sound", "Try the sounds", "Play", "Step to a sound to hear it; Mod: ours, Game: the gun's own",
				"off=Pick one|mod_draw=Mod: gun drawn|mod_knife=Mod: knife drawn|mod_cloth=Mod: pouch rustle|mod_pin=Mod: grenade pin|mod_magazine_out=Mod: magazine out|mod_magazine_in=Mod: magazine in|mod_chamber=Mod: chambering|mod_bolt_back=Mod: bolt back|mod_bolt_home=Mod: bolt home|game_magazine_out=Game: magazine out|game_magazine_in=Game: magazine in|game_chambered=Game: chambering|game_shell=Game: shell in|game_lid_open=Game: feed cover open|game_lid_close=Game: feed cover shut" },
			{ "trigger_press", "Weapon", "Buttons", "Trigger pull to fire", "Higher: a resting finger never fires", "" },
			{ "grips_to_game", "Weapon", "Buttons", "Grips to the game", "Grips also press LB and RB", "", true },
			{ "ads_trigger", "Weapon", "Buttons", "Left trigger aims", "The game's zoom on the left trigger", "", true },
			{ "support_slide_back", "Weapon", "Hands and melee", "Handguard reach back", "Metres behind the game's grip spot", "", true },
			{ "support_slide_forward", "Weapon", "Hands and melee", "Handguard reach forward", "Metres ahead of the game's grip spot", "", true },
			{ "free_hands_release", "Weapon", "Hands and melee", "Let-go delay", "Seconds before an opened hand drops the gun", "", true },
			{ "knife_pitch", "Weapon", "Hands and melee", "Knife angle", "Degrees the blade is raised", "", true },
			{ "knife_yaw", "Weapon", "Hands and melee", "Knife turn", "Degrees turned left or right", "", true },
			{ "knife_roll", "Weapon", "Hands and melee", "Knife roll", "Degrees rolled about the blade", "", true },
			{ "grab_debug", "Weapon", "Testing", "Show grab zones", "Rings around every grab spot", "", true },
			// Tune grab zones: a tuning tool, on the Advanced page (owner 2026-12-04).
			{ "zone_edit", "Weapon", "Tune grab zones", "Zone to tune", "On the gun in your hand; rings show while tuning", "off=Off|handle=Charging handle / bolt / pump|magazine=Magazine / loading port|lid=Lid / revolver frame", true },
			{ "zone_right", "Weapon", "Tune grab zones", "Right", "Centimetres, seen from behind the gun (- left)", "", true },
			{ "zone_up", "Weapon", "Tune grab zones", "Up", "Centimetres (- down)", "", true },
			{ "zone_forward", "Weapon", "Tune grab zones", "Forward", "Centimetres along the barrel (- back)", "", true },
			{ "zone_size", "Weapon", "Tune grab zones", "Size", "Times the zone's normal size", "", true },
			{ "zone_file", "Weapon", "Tune grab zones", "Save", "Save writes every gun to bfvr_zones.ini", "keep=-|save=Save all guns|load=Undo unsaved|reset=Reset this zone", true },
			{ "zone_tunes", "Weapon", "Tune grab zones", "Use tuned zones", "Off: every gun as built, to compare", "", true },
			// #80 (owner 2026-11-24): any crate gun, without attachments, into your hands in the normal campaign; the Weapon
			// Spawner section near the bottom of the page (owner 2026-12-04).
			{ "crate_primary", "Weapon", "Weapon Spawner", "Primary gun", "In your hand a second after you stop; then its attachments below", weapon::crate::choices },
			{ "crate_primary_scope", "Weapon", "Weapon Spawner", "Its scope", "Only what this gun has; Keep: the gun in your hands", weapon::armory::scope_choices },
			{ "crate_primary_magnifier", "Weapon", "Weapon Spawner", "Its magnifier", "Flips behind a red dot", weapon::armory::magnifier_choices },
			{ "crate_primary_accessory", "Weapon", "Weapon Spawner", "Its accessory", "Laser, light, canted irons", weapon::armory::accessory_choices },
			{ "crate_primary_grip", "Weapon", "Weapon Spawner", "Its grip", "Vertical, angled, stubby, potato ...: only what this gun has", weapon::armory::grip_choices },
			{ "crate_secondary", "Weapon", "Weapon Spawner", "Second gun", "Into the second slot; then its attachments below", weapon::crate::choices },
			{ "crate_secondary_scope", "Weapon", "Weapon Spawner", "Its scope", "Only what this gun has", weapon::armory::scope_choices },
			{ "crate_secondary_magnifier", "Weapon", "Weapon Spawner", "Its magnifier", "Flips behind a red dot", weapon::armory::magnifier_choices },
			{ "crate_secondary_accessory", "Weapon", "Weapon Spawner", "Its accessory", "Laser, light, canted irons", weapon::armory::accessory_choices },
			{ "crate_secondary_grip", "Weapon", "Weapon Spawner", "Its grip", "Only what this gun has", weapon::armory::grip_choices },
			{ "unlock_all_weapons", "Weapon", "Weapon Spawner", "All crate weapons", "Every gun in the game's weapon crates can be picked too", "" },

			// HUD
			{ "hud_mode", "HUD", "Placement", "HUD placement", "On the body, or in front of you", "body=On the body|head=In front" },
			{ "hud_distance", "HUD", "Placement", "HUD distance", "Metres in front of you", "" },
			{ "hud_width", "HUD", "Placement", "HUD width", "Metres", "" },
			{ "hud_ammo_gesture", "HUD", "Placement", "Show ammo by", "Health, ammo and grenades at the gun", "magcheck=Mag check|side=Side of the gun|both=Both" },
			{ "hud_marker_distance", "HUD", "Placement", "Marker distance", "Metres, HUD on the body", "", true },
			{ "hud_right", "HUD", "Placement", "HUD in front: right", "cm (- left); HUD in front of you", "", true },
			{ "hud_up", "HUD", "Placement", "HUD in front: up", "cm (- down); HUD in front of you", "", true },
			{ "hud_watch_width", "HUD", "Minimap on the forearm", "Minimap size", "Metres", "" },
			{ "hud_watch_along", "HUD", "Minimap on the forearm", "Along the arm", "cm from the wrist towards the elbow", "", true },
			{ "hud_watch_side", "HUD", "Minimap on the forearm", "Around the arm", "cm towards the thumb (- away)", "", true },
			{ "hud_ammo_width", "HUD", "Counters at the gun", "Counters size", "Health, ammo, grenades; metres", "" },
			{ "hud_ammo_right", "HUD", "Counters at the gun", "Right", "cm (- left), seen from behind the gun", "", true },
			{ "hud_ammo_up", "HUD", "Counters at the gun", "Up", "cm (- down)", "", true },
			{ "hud_ammo_forward", "HUD", "Counters at the gun", "Forward", "cm along the barrel (- back)", "", true },
			{ "hud_show_crosshair", "HUD", "Shown", "Crosshair", "The game's crosshair in the middle", "" },
			{ "hud_show_hit_markers", "HUD", "Shown", "Hit markers", "When your shots hit", "" },
			{ "hud_show_damage", "HUD", "Shown", "Damage direction", "Red arcs; off: they follow the head", "" },
			{ "hud_show_objectives", "HUD", "Shown", "Objectives", "Markers and hints", "" },
			{ "hud_show_prompts", "HUD", "Shown", "Prompts", "Pick up, open", "" },
			{ "hud_show_score", "HUD", "Shown", "Score pop-ups", "Points and awards", "" },
			{ "hud_show_markers", "HUD", "Shown", "World markers", "Squad names and triangles", "" },
			{ "hud_show_minimap", "HUD", "Shown", "Minimap", "On your forearm", "" },
			{ "hud_show_ammo", "HUD", "Shown", "Health and ammo", "At the gun on a mag check", "" },
			{ "hud_show_bottom", "HUD", "Shown", "Weapon and stance icons", "At the bottom", "" },
			{ "hud_show_main", "HUD", "Shown", "Everything else", "Markers, objective text, prompts", "" },
			{ "hud_magazine_check", "HUD", "Shown", "Rounds in a held magazine", "Look at a magazine in your hand", "" },
			{ "hud_watch_pitch", "HUD", "Watch glance", "Head down", "Degrees below the horizon to show the minimap", "", true },
			{ "hud_watch_reach", "HUD", "Watch glance", "Wrist distance", "Metres from the eyes at most", "", true },
			{ "hud_watch_facing", "HUD", "Watch glance", "Wrist facing", "Degrees the inner wrist may turn away", "", true },
			{ "hud_watch_dwell", "HUD", "Watch glance", "Glance time", "Seconds before the minimap shows", "", true },
			{ "hud_magcheck_roll", "HUD", "Mag check", "Roll", "Degrees upside down at least", "", true },
			{ "hud_magcheck_hold", "HUD", "Mag check", "Hold time", "Seconds before the counters show", "", true },

			// Controls
			{ "controls_preset", "Controls", "Buttons", "Button layout", "A preset, or your own below", "default=Default|jump_on_b=Jump on B|custom=Custom" },
			{ "bind_a", "Controls", "Buttons", "Right A", "", "" },
			{ "bind_b", "Controls", "Buttons", "Right B", "", "" },
			{ "bind_x", "Controls", "Buttons", "Left X", "", "" },
			{ "bind_y", "Controls", "Buttons", "Left Y", "", "" },
			{ "bind_left_stick", "Controls", "Buttons", "Left stick click", "", "" },
			{ "bind_right_stick", "Controls", "Buttons", "Right stick click", "", "" },
			{ "bind_menu", "Controls", "Buttons", "Left menu button", "", "" },
			{ "dominant_hand", "Controls", "Moving and turning", "Gun hand", "Left mirrors the controllers", "right=Right|left=Left" },
			{ "move_direction", "Controls", "Moving and turning", "Walk towards", "Where you look, the gun, or the body", "head=Head|gun=Gun|body=Body" },
			{ "right_stick", "Controls", "Moving and turning", "Right stick", "Turn and stance, or the game's aiming", "turn=Turn|look=Aim" },
			{ "turn", "Controls", "Moving and turning", "Turning", "With the right stick", "snap=Snap|smooth=Smooth|off=Off" },
			{ "snap_turn_degrees", "Controls", "Moving and turning", "Snap turn angle", "Degrees per flick", "" },
			{ "stance_flicks", "Controls", "Moving and turning", "Stance by stick", "Right stick down crouches, up stands", "" },
			{ "physical_stance", "Controls", "Moving and turning", "Crouch in the room", "The soldier crouches when you do", "" },
			{ "drive_controls", "Controls", "Driving", "Drive with", "A wheel with the triggers as pedals, or the left stick", "wheel=Steering wheel|stick=Left stick" },
			{ "wheel_lock_degrees", "Controls", "Driving", "Wheel turn for full lock", "Degrees; less is quicker steering", "", true },
			{ "haptics", "Controls", "Vibration", "Vibration", "Shots, explosions, hits and grabs", "" },
			{ "haptics_strength", "Controls", "Vibration", "Vibration strength", "0 to 1", "" },
			{ "panel_opacity", "Controls", "Menus", "Panel opacity", "1 = solid", "" },
			{ "menu_hint", "Controls", "Menus", "How-to hint after loading", "Shown for 8 seconds", "" },
			{ "tutorial_popups", "Controls", "Menus", "Tutorial pop-ups", "Once each, the first time; all on the Help page", "" },
			{ "mark_tap", "Controls", "Menus", "Tap both sticks to mark", "Saves a moment for feedback", "" },
			{ "show_advanced", "Controls", "Menus", "Show advanced settings", "Tuning: hand poses, items on the body, grab zones, the pose editor", "" },
			{ "physical_pad", "Controls", "Menus", "A real gamepad too", "Off: only the VR controllers", "", true },

			{ "rack_over_out", "Skeleton", "Rack fist placement", "Overhand: out to the side", "Metres from the knob, away from the gun", "" },
			{ "rack_over_up", "Skeleton", "Rack fist placement", "Overhand: up", "Metres above the knob", "" },
			{ "rack_under_out", "Skeleton", "Rack fist placement", "Underhand: out to the side", "Metres from the knob, away from the gun", "" },
			{ "rack_under_down", "Skeleton", "Rack fist placement", "Underhand: down", "Metres below the knob", "" },
			{ "pose_edit", "Skeleton", "Pose editor", "Edit grip", "The sliders tune this grip, live wherever it shows", "off=Off|relaxed=Free hand|reach=Reaching|fist=Fist|cup=Cupped|palm=Palming|magazine_ak=AK magazine|magazine_ar=AR magazine|hook=Handle hook|pinch=Handle pinch|underhand=Handle underhand|rack_over=Rack fist over|rack_under=Rack fist under" },
			{ "pose_show", "Skeleton", "Pose editor", "Hold it on", "That hand keeps the grip while you tune it", "off=Off|left=Left hand|right=Right hand" },
			{ "pose_file", "Skeleton", "Pose editor", "Pose file", "bfvr_poses.ini: Save keeps them, Load undoes", "keep=Live|save=Save|load=Load" },
			{ "pose_thumb_bend", "Skeleton", "Pose editor", "Thumb bend", "Degrees at each joint, + closes", "" },
			{ "pose_thumb_side", "Skeleton", "Pose editor", "Thumb sideways", "Degrees at the knuckle, + towards the thumb", "" },
			{ "pose_index_bend", "Skeleton", "Pose editor", "Index bend", "Degrees at each joint, + closes", "" },
			{ "pose_index_side", "Skeleton", "Pose editor", "Index sideways", "Degrees at the knuckle, + towards the thumb", "" },
			{ "pose_middle_bend", "Skeleton", "Pose editor", "Middle bend", "Degrees at each joint, + closes", "" },
			{ "pose_middle_side", "Skeleton", "Pose editor", "Middle sideways", "Degrees at the knuckle, + towards the thumb", "" },
			{ "pose_ring_bend", "Skeleton", "Pose editor", "Ring bend", "Degrees at each joint, + closes", "" },
			{ "pose_ring_side", "Skeleton", "Pose editor", "Ring sideways", "Degrees at the knuckle, + towards the thumb", "" },
			{ "pose_pinky_bend", "Skeleton", "Pose editor", "Pinky bend", "Degrees at each joint, + closes", "" },
			{ "pose_pinky_side", "Skeleton", "Pose editor", "Pinky sideways", "Degrees at the knuckle, + towards the thumb", "" },
			{ "pose_thumb_across", "Skeleton", "Pose editor", "Thumb base across", "+ folds it over the palm, - stands it up", "" },
			{ "pose_thumb_out", "Skeleton", "Pose editor", "Thumb base out", "+ opens it away from the index, - presses it to it", "" },
		};
	}

	std::span<const presentation> catalog()
	{
		return entries;
	}

	const presentation* presentation_of(std::string_view name)
	{
		for (const presentation& entry : entries)
		{
			if (entry.name == name)
			{
				return &entry;
			}
		}
		return nullptr;
	}

	std::span<const std::string_view> catalog_pages()
	{
		return pages;
	}

	bool is_hidden(std::string_view name)
	{
		for (const std::string_view entry : hidden)
		{
			if (entry == name)
			{
				return true;
			}
		}
		return false;
	}

	bool advanced_shown(const registry& store)
	{
		return !store.definition_of("show_advanced") || store.boolean("show_advanced");
	}

	std::string choice_label(std::string_view name, std::string_view value)
	{
		if (name.substr(0, 5) == "bind_")
		{
			input::pad_button button{};
			return input::parse_pad_button(value, button) ? std::string(input::action_label(button)) : std::string(value);
		}
		if (const presentation* entry = presentation_of(name))
		{
			std::string_view rest = entry->choices;
			while (!rest.empty())
			{
				const std::size_t bar = rest.find('|');
				const std::string_view item = rest.substr(0, bar);
				const std::size_t equals = item.find('=');
				if (equals != std::string_view::npos && item.substr(0, equals) == value)
				{
					return std::string(item.substr(equals + 1));
				}
				rest = bar == std::string_view::npos ? std::string_view{} : rest.substr(bar + 1);
			}
		}
		return std::string(value);
	}

	void set_choice_filter(choice_filter next)
	{
		filter = next;
	}

	bool choice_offered(std::string_view setting, std::string_view value, const registry& store)
	{
		const choice_filter current = filter.load();
		return !current || current(setting, value, store);
	}
}
