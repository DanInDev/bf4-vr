#pragma once

#include "physics/loose_body.hpp"
#include "weapon/magazine_flight.hpp"
#include "weapon/reload.hpp"
#include "weapon/vec.hpp"

// Physical reload gestures (issue #14): turns the off hand, its grip, the reload button and the
// gun's magazine and slide positions into reload events, and says where to draw the magazine.
// Engine-free, all positions in one space (OpenXR LOCAL, metres). Tested by tests/reload_test.cpp.
namespace bfvr::weapon
{
	// The charging handle's two grab zones, per gun where they differ from hand_config's rack_* fields (#69;
	// weapon/profiles rack_zones_for starts from those, so the defaults live in one place).
	struct rack_zone_shape
	{
		v3 over_offset;
		float over_reach{};
		v3 under_offset;
		v3 under_radii;
	};

	struct hand_frame
	{
		float seconds{};      // since the last update
		bool hands_valid{};   // both drawn hands and the gun points are known
		v3 off_hand;          // the off hand (holds magazines, racks)
		q4 off_rotation;      // its aim rotation (a held magazine turns with it)
		bool has_palm{};
		v3 off_palm;          // the off hand's grip point: grabs are measured from here (else from off_hand)
		v3 gun_hand;
		q4 gun_rotation;      // aim rotation; -z points down the barrel
		v3 magwell;           // where the gun holds its magazine (Wep_Mag)
		q4 magazine_rotation; // the seated magazine's rotation
		bool has_slide{};
		v3 slide;             // bolt / charging handle (Wep_Slide), when the gun frame is unknown
		bool has_root{};
		v3 root;              // the gun's frame (Wep_Root: +z along the barrel, +y up)
		q4 root_rotation;
		v3 chest;             // magazine pouch: below the head
		// #57: the magazine zone is a capsule from the pouch down to the off-side hip.
		bool has_chest_hip{};
		v3 chest_hip;
		float chest_reach{};  // 0: hand_config::reach_chest
		// Where the drawn fist holds the magazine (top, rotation), when the hand drawing knows; otherwise
		// the hold offsets below place it from the off hand.
		bool has_held{};
		v3 held_top;
		q4 held_rotation;
		float held_tilt{};    // radians the drawn magazine was turned aside (hand_result::magazine_tilt applied)
		bool palming{};       // AR palming allowed (setting palm_reload)
		// The charging handle's knob in the gun frame (Wep_Root axes) when known for this gun
		// (weapon/profiles); otherwise hand_config's per-variant point.
		bool has_handle_point{};
		v3 handle_point;
		// #97: the handle can be worked from the gun's other side too (weapon/profiles handle_both_sides: FAMAS, AK-12, P90, G36C, QBB-95):
		// a second rack zone at the knob mirrored across the gun's mid-plane (x flipped); the nearer one is taken.
		bool handle_both_sides{};
		// Where this gun's magazine is grabbed, from the seated Wep_Mag in Wep_Root axes (weapon/profiles
		// magazine_grab_for); otherwise magazine_grab_drop straight below it.
		bool has_magazine_grab{};
		v3 magazine_grab;
		// Owner 2026-11-24: the seated magazine is taken near its bottom third, with a generous zone. > 0: the magazine's
		// length below the magwell (metres); the zone sits magazine_grab_fraction of it down the way out, magazine_zone_reach
		// wide. 0 (a top or drum magazine): the grab point above.
		float magazine_length{};
		// The way this gun's magazine leaves its well (weapon/profiles magazine_way_out_for): degrees from straight down
		// (gun -y) in the gun's mid-plane, + forward along the barrel. The rail it rides out and in, its drop and the AK
		// knock-out follow it; without it, straight down (the AK-12 and SCAR-H, the reference).
		bool has_way_out{};
		float way_out_degrees{};
		// A pump gun cycled by hand (reload_profile manual_cycle with a pump): the handle point is the fore-end, which is
		// also where the two-handed hold takes it. No rack zone there; the held hand pumps it (hand_result pumping).
		bool pump{};
		// #99: a pistol or revolver held two-handed (weapon::pistol_cup): its magazine well is in the grip, where the off hand
		// cups the gun hand, so an empty hand there is the cup's, not the seated magazine's.
		bool cup_grip{};
		// #96: a turn bolt worked in its four steps (reload::turning(), setting bolt_steps). The bolt (Wep_Slide) turns about
		// its own axis through bolt_pivot (Wep_Root x, y) by bolt_lift_radians (the game's own cycle: 56.4 or 73.7 degrees,
		// knob up) and travels bolt_travel back. handle_point is the knob lifted (where the game's hand rides it back).
		bool bolt_turn{};
		v3 bolt_pivot;
		float bolt_lift_radians{};
		float bolt_travel{ 0.103f };
		// A tube gun (reload_profile tube): magwell is the loading port; nothing to grab there with an empty hand, a held
		// shell goes in when brought to it (no rail lock, no palming).
		bool tube{};
		// A belt-fed gun (reload_profile belt) with its points from the drawn rig (body::weapon_points has_belt_feed): the
		// lid's hinge and grab point (as drawn), the feed tray and the belt end at the box mouth; the lid's full opening.
		bool belt{};
		// A top-break revolver (reload_profile revolver): the same hinged-part points, the lid being the frame (its grab
		// point on the barrel); the speedloader goes in at the open cylinder (magwell), no rail lock, no palming.
		bool revolver{};
		bool has_belt_points{};
		v3 lid_hinge;
		v3 lid_grab;
		v3 feed_tray;
		v3 belt_end;
		float lid_degrees{ 102.6f };
		// #157: this gun's magazine eject speed (weapon/gun_traits magazine_eject_speed); 0: hand_config's eject_speed.
		float eject_speed{};
		// #69: this gun's own handle zones (weapon/profiles rack_zones_for), else hand_config's.
		bool has_rack_shape{};
		rack_zone_shape rack_shape;
		// Per-gun tuning (weapon/zone_tuning, panel Weapon > Tune grab zones): each zone moved in the gun frame (Wep_Root
		// axes, metres) and its reach scaled. The handle's moves the knob (a pump's fore-end), the magazine's its grab
		// point (a tube's loading port), the lid's the lid's (a revolver frame's) grab point.
		v3 handle_shift;
		float handle_size{ 1.0f };
		v3 magazine_shift;
		float magazine_size{ 1.0f };
		v3 lid_shift;
		float lid_size{ 1.0f };
		bool grip{};          // off-hand grip held
		bool button{};        // reload button held (AR: magazine release / bolt catch)
		// Empty hands (#38): the off hand holds the gun by the handguard and the free gun hand is passed as
		// off_hand: it may only rack (no magazine or pouch grabs; the magazine stays drawn with the gun).
		bool handle_only{};
		// #47: a discarded magazine flies on with the velocity it left with and comes to rest on the floor
		// (OpenXR STAGE floor in LOCAL); off, or no floor known: the old short straight drop.
		bool throw_flight{ true };
		bool floor_valid{};
		float floor_y{};
		// Grip lock (setting grip_lock): a magazine near the magwell rides a rail along the magwell's axis
		// (in and out), drawn upright, and the drawn hand is locked onto it with the game's grip until it
		// seats or leaves; after seating the hand stays on it while the grip is held. Needs has_root.
		bool grip_lock{};
		// #61: with the game's world and its ground, a discarded magazine is a rigid body on the level's real
		// ground (physics/loose_body), lying 30 s and going only unseen; floor_y is then its fallback under
		// ground not known yet. local = rotate(world_to_local, world - world_origin). Without them: the flight
		// above.
		bool has_world{};
		v3 world_origin;
		q4 world_to_local;
		physics::ground_source* ground{};
		bool has_view{};      // the head (LOCAL): a lying magazine never goes while looked at
		v3 view_position;
		v3 view_forward;
	};

	enum class magazine_draw
	{
		with_gun,
		in_hand,
		falling,
		hidden,
	};

	struct hand_result
	{
		static constexpr int max_events = 4;
		reload_event events[max_events]{};
		int count{};
		bool off_hand_busy{}; // the off-hand grip belongs to the reload (hand in a reload zone): keep it from the game
		// The zone the open off hand is in (a haptic tick on entering it); none while holding or racking.
		enum class zone { none, magazine, handle, chest } in_zone{ zone::none };
		// #40: how far the open off hand has snapped onto the seated magazine (0..1, by distance in the
		// magazine zone): the drawn hand takes the game's magazine grip on it, so the grab does not jump.
		float magazine_snap{};
		// Owner 2026-11-24: how far down the seated magazine the snapped hand closes (metres from its top; 0: the game's own grip).
		float magazine_grab_depth{};
		float lock_grab_depth{}; // the same for the grip lock on the seated magazine (0 while it guides a held one)
		// Zone centres and reaches (grab_debug): magazine body, charging handle, chest pouch.
		v3 zone_centre[3];
		float zone_reach[3]{};
		bool has_chest_hip{}; // #57: the pouch zone is a capsule down to this point (its reach as zone_reach[2])
		v3 chest_hip;
		bool has_lid_zone{};  // a belt-fed lid or revolver frame: its grab point and reach (grab_debug)
		v3 lid_centre;
		float lid_reach{};
		bool has_handle{};
		// The underhand handle zone (grab_debug: an ellipsoid in the gun frame), when the gun frame is known.
		bool has_under_zone{};
		v3 under_centre;
		v3 under_radii;
		// Racking: the off hand holds the charging handle (handle_in_gun, Wep_Root axes when has_root)
		// and has pulled it this far back along the barrel (0..slide_travel).
		bool racking{};
		bool rack_underhand{}; // grabbed in the underhand zone: the fist holds the knob palm up from below
		float rack_side{};     // the handle's side of the gun (rack_side): +1 left, -1 right, 0 on top
		v3 handle_in_gun;
		float rack_pull{};
		bool handle_mirrored{}; // #97: the handle zone in use is the mirrored knob (the gun's other side)
		// This update the pull reached rack_pull (once per stroke): the rack will count on release.
		// The rear-stop cue (sound and tick); the release plays the bolt going home.
		bool rack_at_rear{};
		// A pump gun (hand_frame pump): the off hand holding the fore-end slides it back (rack_pull, handle_in_gun as for
		// racking) without leaving the two-handed hold; drawn like racking, but the hand stays the hold's.
		bool pumping{};
		// #96, a turn bolt: drawn every frame while bolt_drawn (it stays where the hand left it): turned bolt_turn radians up
		// and bolt_pull metres back. bolt_held: the hand is on the knob (handle_in_gun is the knob as turned, rack_pull its
		// pull). knob_* in the reload frame: the knob now, at rest (down, forward) and lifted, for the pipe and the probes.
		bool bolt_drawn{};
		bool bolt_held{};
		float bolt_turn{};
		float bolt_pull{};
		float bolt_lift{}; // 0 down .. 1 fully up
		v3 knob_now;
		v3 knob_rest;
		v3 knob_up;
		// Belt-fed: the lid's opening to draw (0 shut .. 1 fully up), the belt (0 laid, 1 hanging from the box, 2 its end in
		// the off hand at belt_position / off-hand rotation), and whether the hand holds the lid.
		float lid{};
		int belt_draw{};
		v3 belt_position;
		q4 belt_rotation;
		bool lid_held{};       // and while held, handle_in_gun is the lid's grab point (gun axes): the drawn hand stays on it (#95)
		// #95: the hand is at the lid or the belt, or holds one: their grip, not the accessory touch's (the M240's and
		// M249's optic sits on the lid, so the touch took the grip and the belt dropped the next frame).
		bool belt_zone{};
		magazine_draw draw{ magazine_draw::with_gun };
		bool in_fist{};       // in_hand and held: the drawn fist holds it (else at magazine_position, e.g. sliding home)
		v3 magazine_position; // for in_hand, falling and hidden
		q4 magazine_rotation;
		// A second magazine to draw (extra meshes, #36; the rig has one): the one still seated while the hand
		// holds a new one, the caught one in the fist (palmed, drawn untilted), or one falling.
		enum class extra_magazine { none, seated, in_fist, falling } extra{ extra_magazine::none };
		v3 extra_position; // falling: its top
		q4 extra_rotation;
		// AR palming (frame.palming): a new magazine brought to the magwell of a loaded gun turns aside in
		// the hand (ready); the button drops the old one into the same hand (caught); turning the hand so
		// the new one lines up with the magwell seats it, and the old one stays in the hand. The game has one
		// magazine mesh: the new magazine is drawn, the caught one is not.
		enum class palm_stage { none, ready, caught } palm{ palm_stage::none };
		bool palm_ready_now{}; // this update the hand became ready (a tick)
		bool palm_locked{};    // owner 2026-11-16: the palming lock holds the off hand on the gun
		float magazine_tilt{}; // radians the held magazine is turned aside (tilt_magazine)
		float palm_misalign_degrees{}; // caught: the new magazine's lean about the barrel from the catch pose
		float palm_off_degrees{};      // caught: its whole angle from the catch pose
		v3 palm_gap;                   // caught: its top less the magwell
		// Grip lock: the drawn off hand holds the magazine at lock_position / lock_rotation (its top and
		// rotation, as magazine_position) with the game's magazine grip, at this weight (0 or 1).
		float hand_lock{};
		bool seated_hold{}; // the off hand holds the seated magazine (a magwell hold): it steers the gun like the handguard grab
		v3 lock_position;
		q4 lock_rotation;
		bool guided{};      // the held magazine rides the magwell's rail
		float rail_depth{}; // guided: how far below the magwell its top is (metres along the rail)
		// The held magazine against the rail (for the report): its top's depth below the magwell, its distance
		// off the rail and its angle from how it sits.
		float rail_probe_depth{};
		float rail_probe_off{};
		float rail_probe_degrees{};
		int rail_probe_flags{}; // 1 grip, 2 armed, 4 well free, 8 aligned, 16 guided this update, 32 left this update
		bool stow_zone{};     // a held magazine can be put back: the hand is in the (larger) stow zone
		float stow_reach{};   // that zone's reach around the pouch-to-hip line
		bool loose{};         // a discarded magazine is in the world (flying or lying)
		bool loose_resting{}; // #61: lying on the ground
	};

	struct hand_config
	{
		float reach_magazine{ 0.10f }; // off hand this close to the magwell grabs / catches; a held magazine this close seats
		float reach_slide{ 0.085f };
		float reach_chest{ 0.13f }; // the magazine pouch, low on the chest (body_rig)
		// Putting a held magazine back: the pouch-to-hip zone this many times larger (headset 2026-11-14: hard to
		// find; a stow marker shows it while a magazine is in the hand).
		float stow_reach_scale{ 1.6f };
		float rearm_distance{ 0.18f }; // a magazine taken from the gun must leave this far before it can go in
		float rack_pull{ 0.04f };      // pulled back this far along the barrel before letting go = rack
		float pump_reach{ 0.12f };     // a pump gun: the held hand this near the fore-end works it
		float lid_reach{ 0.14f };      // belt-fed: the hand this near the lid's grab point takes the lid (#95: 0.10 was too tight)
		float lid_swing_seconds{ 0.09f }; // ... let go, it swings the rest of the way (The Great Destroyer, src/handmag.cpp)
		// #95 (owner 2026-11-24): a belt-fed lid let go this far open or more stays open (swings up); it shuts only when
		// pushed down below it. The revolver's frame keeps halfway (#132: it must not flip open by itself).
		float lid_stays_open{ 0.15f };
		// ... and the held lid lets go when the hand moves this many lid_reach from its grab point (it was dragged shut).
		float lid_hold_reach{ 2.5f };
		float belt_reach{ 0.09f };     // the hand this near the belt end (or the laid belt) takes it
		float belt_lay{ 0.08f };       // the held belt end this near the feed tray lays itself
		float flick_close_rate{ 3.0f }; // a revolver open: the barrel's up component rising this fast (1/s, ~170 deg/s) shuts it
		float flick_close_max_pitch{ 0.5f };  // #132: ... unless it ends up pointing steeper than ~30 deg up (that is the tip to empty)
		float revolver_open_fraction{ 0.35f }; // #132: the cylinder swung out by hand this far opens (a tenth flipped it open)
		float empty_pitch{ 0.75f };     // #132: open and the barrel's up component above this (~50 deg up) ...
		float empty_seconds{ 0.15f };   // ... this long: the cylinder empties
		float pump_return{ 0.015f };   // ... and a stroke that reached rack_pull cycles once back within this of the start
		float fall_seconds{ 0.6f };    // a dropped magazine falls this long, then disappears (no floor known, or flight off)
		float flick_seat_delay{ 0.25f }; // AK: after the old magazine is knocked out, the new one seats this much later
		// AK quick reload, two motions (owner 2026-11-15: it flicked the old one away and the new one was in at once):
		// after the flick the new magazine seats only once it has left the magwell this far and is pushed in again.
		float flick_rearm{ 0.05f };
		float flick_seat_reach{ 0.03f }; // ... and is pushed back up to within this below the magwell (or past it)
		float flick_speed{ 1.2f };     // AK quick reload: the old magazine is pushed out of the magwell this fast (m/s)
		float eject_speed{ 1.0f };     // a released magazine not caught leaves the magwell this fast (m/s), plus the gun's motion (1.5 felt too fast)
		// Where the magazine's top (the Wep_Mag origin) sits relative to the hand holding it, in the
		// controller's aim axes (x right, y up, -z forward): AR held from below, AK by the sides.
		v3 hold_ar{ 0.0f, 0.13f, -0.03f };
		v3 hold_shell{ 0.0f, 0.02f, -0.03f }; // a tube gun's shell: in the fingers, not a magazine's top above the fist
		v3 hold_ak{ 0.0f, 0.07f, -0.03f };
		// Charging handle in the gun frame (Wep_Root, +z along the barrel, metres): AR at the rear of the
		// receiver on top, AK on the receiver above the magazine (either side within the reach).
		v3 handle_ar{ 0.0f, 0.06f, 0.20f };
		v3 handle_ak{ 0.0f, 0.03f, 0.40f };
		float reach_handle{ 0.085f };
		// The charging handle's two grab zones (owner, 2026-11-15), Wep_Root axes from the knob with x
		// towards the handle's side of the gun (rack_side): overhand at the handle's level, out on its side
		// and a little above (a sphere); underhand a larger region below it (an ellipsoid, radii out, down
		// and along the barrel; short along the barrel so the handguard ahead stays the two-handed grab's).
		v3 rack_over_offset{ 0.03f, 0.03f, 0.0f };
		float rack_over_reach{ 0.09f };
		v3 rack_under_offset{ 0.02f, -0.09f, 0.0f };
		v3 rack_under_radii{ 0.10f, 0.12f, 0.06f };
		// In both zones the hand counts as underhand this far below the knob's height.
		float rack_under_below{ 0.01f };
		// The magazine is grabbed by its body, this far below where it seats (gun frame -y): on an AK the
		// charging handle sits only ~3 cm from the magwell, the hand on the magazine well below it.
		float magazine_grab_drop{ 0.08f };
		float magazine_grab_fraction{ 0.65f };
		// The locked hand on the seated magazine closes this far down it (owner 2026-12-13: hand and fingers a little higher
		// than the zone's lower third, "not too much").
		float seated_grab_fraction{ 0.5f }; // the zone's centre this far down a known magazine length: on its lower third (0.75 put the hand under an M416 magazine, monitor 2026-11-24)
		float magazine_zone_reach{ 0.13f };    // ... and its reach there (the handle and handguard zones still win where they overlap)
		// Ahead of the magwell along the barrel is the handguard (the two-handed grip), not the magazine.
		float magazine_ahead_limit{ 0.03f };
		// #40: the hand is fully snapped onto the seated magazine this close to its grab point.
		float magazine_snap_full{ 0.05f };
		// How far the charging handle (and the drawn bolt) can come back.
		float slide_travel{ 0.08f };
		// A magazine pushed in slides from the hand into the magwell over this long.
		float seat_seconds{ 0.1f };
		// Palming: the new magazine turns aside this far (top towards the gun's left, about the barrel axis
		// through its body palm_pivot_drop below the top), easing over palm_tilt_seconds, leaving the
		// magwell to the old one. Ready ends once the hand takes the catch point (the untilted magazine's
		// top) farther than palm_leave from the magwell. Caught, the new one seats once its top is within
		// palm_seat_reach and it lines up within palm_align_degrees.
		float palm_tilt_degrees{ 40.0f };
		float palm_pivot_drop{ 0.07f };
		float palm_tilt_seconds{ 0.12f };
		float palm_leave{ 0.16f };
		// Owner 2026-11-16 (with grip_lock): once palming is ready, the off hand is held where it was on the gun; the
		// controller this far from that place lets go.
		float palm_lock_leave{ 0.12f };
		float palm_seat_reach{ 0.08f };
		float palm_align_degrees{ 15.0f };
		float palm_max_degrees{ 45.0f }; // and its whole angle from the catch pose stays within this
		// Grip lock: the rail runs lock_rail below the magwell along the gun's down axis. A held magazine
		// whose top comes within lock_catch of it, turned within lock_align_degrees of the seated
		// magazine, locks on; pushed up to within lock_seat_depth of the magwell it seats; more than
		// lock_leave off the rail, past its end or with the grip open it is free again.
		float lock_rail{ 0.10f };
		float lock_catch{ 0.10f };  // monitor 2026-11-14: the fist's top lands 2-11 cm off the axis for one hand pose
		float lock_align_degrees{ 50.0f }; // a forward-pointing fist holds it ~30-47 degrees off
		float lock_seat_depth{ 0.03f };
		float lock_leave{ 0.16f };
		// #61: the magazine as a box (Wep_Root axes, from its top down): half width, length and depth.
		v3 magazine_half{ 0.015f, 0.095f, 0.04f };
		float seen_degrees{ 55.0f }; // within this of the view's centre counts as seen
	};

	// A held magazine (its top, the Wep_Mag origin, and rotation) turned by angle radians about the barrel
	// axis of the gun frame it would sit in, through its body pivot_drop below the top. seated: the
	// magazine's rotation relative to that frame (Wep_Root). Positive turns the top towards the gun's
	// left (+x), the off hand's outside.
	void tilt_magazine(v3& top, q4& rotation, q4 seated, float angle, float pivot_drop);
	// #38, the gun in the off hand: the free gun hand's grip at palm takes the gun back by its pistol grip
	// (true) rather than starting a reload step, when the palm is within regrip_reach of the grip and nearer
	// it than every reload zone of last (the previous update's zones).
	bool grip_before_reload(v3 palm, v3 grip, float regrip_reach, const hand_result& last);
	// Which charging-handle zone a palm is in (hand_config's rack zones around the knob, in the gun frame
	// given by root_rotation; side +1: the handle is on the gun's left (+x), -1 its right, 0 on top).
	enum class rack_zone { none, over, under };
	struct rack_zone_test
	{
		rack_zone zone{ rack_zone::none };
		float over_distance{ 1e9f }; // palm to the overhand zone's centre, metres
		float under_scaled{ 1e9f };  // the palm in the underhand ellipsoid's radii (< 1 inside)
		v3 over_centre;
		v3 under_centre;
	};
	rack_zone_test rack_zone_of(v3 palm, v3 knob, q4 root_rotation, float side, const hand_config& config);
	// The gun wants charging: nothing chambered, or the bolt held open. Only then is the large underhand handle
	// zone there (the overhand one always is).
	bool needs_rack(const gun_state& state);
	// The handle's side from its knob in the gun frame (+x left); AK-pattern guns default to the right.
	float rack_side(v3 handle_in_gun, bool ak);
	// #97: with a handle both sides can work, whether the mirrored knob's zone takes the grab: only a zone that can rack
	// (an underhand zone only while the gun needs charging, as for the own knob), and the nearer one when both can.
	// #96: a turn bolt's lift from the hand: 0 at the knob's rest angle about the pivot, 1 turned up by lift_radians
	// (a turn about -z of the gun frame, as the game turns Wep_Slide), clamped. Points in gun axes (only x, y count).
	float bolt_lift_of(v3 hand, v3 pivot, v3 knob_rest, float lift_radians);
	// The knob at rest (down) from the knob lifted, and turned up by lift (0..1) of lift_radians about the pivot.
	v3 bolt_knob_turned(v3 knob_rest, v3 pivot, float angle_up);
	bool prefer_mirrored(const rack_zone_test& own, const rack_zone_test& across, bool needs_charging);
	// Angle between two rotations, degrees.
	float angle_between(q4 a, q4 b);
	// Palming: how far a magazine held at in_gun (rotation relative to Wep_Root) still leans about the
	// barrel axis (+z) from target_in_gun, degrees; turns about other axes do not count.
	float palm_lean_degrees(q4 in_gun, q4 target_in_gun);

	class reload_hands
	{
	public:
		explicit reload_hands(const hand_config& config = {}) : config_(config) {}
		hand_result update(reload& gun, const hand_frame& frame);
		void reset();

	private:
		void emit(hand_result& result, reload_event event);
		void start_fall(v3 from, q4 rotation, v3 velocity, const hand_frame& frame);

		hand_config config_;
		bool last_grip_{};
		bool last_button_{};
		bool rack_mirrored_{}; // #97: the running stroke holds the mirrored knob
		bool racking_{};
		float lid_{};         // belt-fed: the lid's opening, 0..1
		bool lid_held_{};
		float lid_closed_angle_{}; // the lid grab's angle about the hinge when shut (gun frame, radians)
		float lid_hand_offset_{};  // the hand's angle minus the lid grab's when taken
		bool belt_armed_{};        // the held belt end has been away from the tray (a belt lifted off it is not laid back at once)
		float last_pitch_{};       // the revolver: the barrel's up component last frame (flick shut)
		bool has_last_pitch_{};
		float tipped_for_{};       // #132: seconds the open revolver has pointed steeply up
		bool emptied_{};           // #132: emptied on this tip (again only after it came back down)
		bool flicking_{};          // #132: the barrel is rising fast; the close is decided when the flick ends
		bool bolt_hold_{};   // #96: the hand holds the turn bolt's knob
		v3 bolt_offset_;      // the hand from the knob when it took it (gun axes)
		float bolt_lift_{};   // 0..1, where the bolt is turned (stays when let go)
		float bolt_pull_{};   // metres back (stays when let go)
		bool pumping_{};    // pump gun: the held hand is on the fore-end, tracked from pump_start_
		bool pump_back_{};  // this stroke reached rack_pull
		v3 pump_start_;
		bool rack_underhand_{};
		bool rack_full_{};
		v3 rack_start_;
		bool insert_armed_{};
		bool flick_rearm_{}; // after an AK flick: armed again at flick_rearm from the magwell (not rearm_distance)
		bool flick_second_{}; // re-armed after a flick: it seats only within flick_seat_reach (the second push)
		q4 held_relative_; // the held magazine's rotation relative to the gun hand
		magazine_flight flight_;
		physics::loose_body loose_; // #61: on the real ground (world)
		bool loose_on_{};
		float seat_pause_{}; // AK two-step reload: seconds until the new magazine may seat after the flick
		// Smoothed velocities of the off hand's palm and the magwell (#47: a released magazine keeps them).
		bool have_last_{};
		v3 last_palm_;
		v3 last_magwell_;
		v3 palm_velocity_;
		v3 magwell_velocity_;
		bool seating_{};
		float seat_time_{};
		v3 seat_from_;
		q4 seat_rotation_;
		hand_result::palm_stage palm_{ hand_result::palm_stage::none };
		float tilt_{};          // radians, eased
		q4 catch_in_gun_;       // the hand's magazine (untilted) relative to the gun at the catch
		bool kept_old_{};       // palmed in: the hand holds the old magazine (not drawn: the mesh is in the gun)
		bool keep_snap_{};      // #40: a magazine just pulled out, the hand not yet out of the magazine zone
		bool guided_{};         // grip lock: the held magazine rides the rail
		bool pulling_out_{};    // grip lock: guided out of the gun after a grab (not armed to seat)
		bool lock_hold_{};      // grip lock: seated by the locked hand, the grip still held on it
		// Palming lock: the off hand where it was on the gun when palming got ready (gun frame).
		bool palm_lock_on_{};
		v3 palm_lock_hand_;
		v3 palm_lock_palm_;
		q4 palm_lock_rotation_;
		// Grip lock: where the magazine sat against the off hand when it locked (the hand's aim axes). Locked, the
		// fist no longer draws it, and the controller's fixed guess can be far off it (headset 2026-11-14: off the
		// rail, unlocked, locked again: a flicker that never seated).
		bool has_guide_hold_{};
		v3 guide_offset_;
		// Taken out of the gun and not yet re-armed: the magazine where the controller took it (hand frame). The re-arm
		// measures this, not the drawn fist, which eases onto the magazine for a few frames after the pull-out (P90,
		// taken 16 cm from its magwell: the fist read 18 cm off, armed, then seated it again; monitor 2026-11-17).
		bool from_gun_{};
		v3 from_gun_offset_;
		q4 guide_rotation_;
	};
}
