#include "stereo/scope.hpp"

#include <algorithm>
#include <atomic>

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <mutex>

#include "body/arm_pose.hpp"
#include "common/log.hpp"
#include "common/settings_store.hpp"
#include "input/vr_controls.hpp"
#include "stereo/eye_pass.hpp"
#include "stereo/lens_math.hpp"
#include "stereo/optic_model.hpp"
#include "stereo/scope_compose.hpp"
#include "stereo/eyepiece_finder.hpp"
#include "stereo/scope_math.hpp"
#include "weapon/optic_catalog.hpp"
#include "weapon/sight_state.hpp"
#include "weapon/zoom_mesh.hpp"

namespace bfvr::stereo
{
	namespace
	{
		constexpr float degree = 3.14159265f / 180.0f;
		// The game zooms the red dot 45 -> 40 deg (1.14x): no lens picture below this.
		constexpr float min_magnification = 1.25f;
		constexpr ULONGLONG hip_settle_ms = 1000; // the zoom eases back after aiming
		constexpr ULONGLONG weapon_fresh_ms = 250;
		// AK-12 flip magnifier, measured against the drawn gun in ADS (re/notes/weapon.md, "Magnified sights"):
		// its housing 522 px apart between the eyes (64 mm) = 14.9 cm ahead of the sight's eye point, the
		// rear lens opening 1.45 cm in radius.
		constexpr scope_math::lens magnifier_lens{ 0.148f, 0.0145f, 0.3f };
		// #139 scope_glass: the picture is read by angle inside the optic's own glass; its render FOV is set from the
		// reach the glass needs (lens_math::glass_picture_reach), the disc over `crop` of the render's height (the scissor
		// keeps the rest out). #158/#159: with the picture centred on the sight line its sharpness against the eye's is about 2 x crop, whatever
		// the power: 0.55 gives ~1.1 picture pixels per eye pixel (0.45 gave 0.9; the headset's off-axis renders ~0.25).
		constexpr scope_math::lens glass_lens{ 0.148f, 0.11f, 0.55f };
		// #39, sights live without the game's aim: with the magnifier flipped in (sight_state), or a sight
		// the game has zoomed through before, the lens picture also runs at the hip, at the zoom learned
		// while the game last aimed through it (the AK-12 magnifier's measured 1.73x until then), for an
		// eye within this far of the sight line.
		constexpr float magnifier_default = 1.73f;
		// O2: at the hip the picture is rendered while the optic model says light could come through to the eye
		// (optic_model::reach), from this far outside that reach, so the picture is ready before the first light (the
		// glass shows dark until then). It replaced a fixed 3 cm off the line, where the picture switched on.
		constexpr float hip_picture_margin = 0.02f;

		std::mutex lock;
		scope_request request;
		float game_fov{};
		float hip_fov{ 45.0f * degree };
		ULONGLONG aiming_changed_at{};
		bool was_aiming{};
		scope_math::magnification_memory learned;
		weapon::sight_state last_sight;
		std::atomic<float> optic_power{};
		std::atomic<float> optic_level_fov{};
		std::atomic<std::uint64_t> optic_id{};
		std::atomic<std::uint64_t> optic_key{}; // O1: the gun, its optic and the level (the eyepiece finder's memory)
		std::atomic<std::uint64_t> gun_kit{};
		std::atomic<bool> optic_zoom_card{};
		std::atomic<bool> optic_magnifier{};
		std::atomic<int> optic_vision{}; // weapon::optic_vision of the held optic (#166)
		std::atomic<float> optic_field{ 0.38f };
		std::atomic<float> optic_exit_pupil{ 0.004f };
		std::atomic<float> optic_eye_relief{}; // O4: metres behind the eyepiece, the real optic's (catalog)
		constexpr float default_eyepiece = 0.148f, default_eyepiece_radius = 0.02f;
		std::atomic<float> optic_eyepiece{ default_eyepiece };
		std::atomic<float> optic_eyepiece_radius{ default_eyepiece_radius };
		std::atomic<bool> optic_eyepiece_known{};
		bool last_at_hip{};
		// The pipe "optic" report: the held optic's record and the sighting eye in its frame.
		const weapon::optic_record* last_record{};
		optic_model::eye_place last_place{};
		float last_reach{ -1.0f };
		bool last_place_valid{};

		float perpendicular(const pose& eye, const float (&point)[3], const float (&direction)[3])
		{
			const float d[3] = { eye.position[0] - point[0], eye.position[1] - point[1], eye.position[2] - point[2] };
			const float along = d[0] * direction[0] + d[1] * direction[1] + d[2] * direction[2];
			const float p[3] = { d[0] - along * direction[0], d[1] - along * direction[1], d[2] - along * direction[2] };
			return std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
		}

		void sight_direction(const body::weapon_points& points, float (&direction)[3])
		{
			const float* q = points.root_rotation;
			const float* v = points.sight_direction;
			const float t[3] = { 2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0]) };
			direction[0] = v[0] + q[3] * t[0] + (q[1] * t[2] - q[2] * t[1]);
			direction[1] = v[1] + q[3] * t[1] + (q[2] * t[0] - q[0] * t[2]);
			direction[2] = v[2] + q[3] * t[2] + (q[0] * t[1] - q[1] * t[0]);
			const float n = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
			for (float& c : direction)
			{
				c = n > 0.0f ? c / n : 0.0f;
			}
		}
	}

	void scope_on_view_copy(float game_fov_y, const pose& rendered_eye, const head_sample& head)
	{
		const ULONGLONG now = GetTickCount64();
		const bool aiming = input::game_aiming();
		if (aiming != was_aiming)
		{
			aiming_changed_at = now;
			was_aiming = aiming;
		}
		if (!aiming && now - aiming_changed_at > hip_settle_ms && game_fov_y > 10.0f * degree && game_fov_y < 170.0f * degree)
		{
			hip_fov = game_fov_y;
		}
		const settings::registry& store = settings::global();
		const float game_zoom = scope_math::magnification(hip_fov, game_fov_y);
		const weapon::sight_state sight = weapon::read_sight_state();
		const std::lock_guard guard(lock);
		// The game's zoom for this weapon and level, once its zoom-in has settled.
		if (aiming && now - aiming_changed_at > hip_settle_ms && sight.valid && sight.current > 0)
		{
			learned.remember(sight.weapon, sight.current, game_zoom);
		}
		float zoom = game_zoom;
		bool wanted = aiming && game_zoom >= min_magnification;
		// At the hip: the magnifier (marked in the data), or any sight whose zoom the game has shown (a 4x).
		// Until the game has shown a level's zoom: the magnifier's measured 1.73x, a magnified scope's
		// nominal zoom (weapon/optics), else none.
		// #138: first the game's own zoom data for the selected level (every optic, no name table): a red dot or
		// holo comes out below min_magnification, so it gets no picture.
		const float data_zoom = weapon::zoom_power(sight);
		const bool magnifier = sight.selected_type == weapon::sight_type::magnifier;
		const bool scope_level = sight.selected_type == weapon::sight_type::none && sight.optics.magnified;
		const float unlearned = magnifier ? magnifier_default : scope_level ? sight.optics.magnification : 1.0f;
		const float hip_zoom = data_zoom > 0.0f ? data_zoom
			: sight.valid && sight.selected > 0 ? learned.lookup(sight.weapon, sight.selected, unlearned) : 1.0f;
		bool at_hip = !aiming && hip_zoom >= min_magnification;
		optic_power = sight.valid && sight.selected > 0 ? hip_zoom : 0.0f;
		// The drawn gun and its optic, whatever level is selected: the arm code keeps its sight line per kit. Not published
		// while the sight state or the attachments are unreadable (they drop out for a frame now and then: a 0 or a kit
		// without its optic between two readings of the same gun forgot its line).
		if (sight.valid && sight.weapon[0] && sight.attachments_known)
		{
			std::uint64_t kit = 1469598103934665603ull;
			for (const char* c = sight.weapon; *c; ++c)
			{
				kit = (kit ^ static_cast<unsigned char>(*c)) * 1099511628211ull;
			}
			kit = (kit ^ 0x2Fu) * 1099511628211ull;
			for (const char* c = sight.optic; *c; ++c)
			{
				kit = (kit ^ static_cast<unsigned char>(*c)) * 1099511628211ull;
			}
			static std::uint64_t logged_kit = 0;
			if (kit != logged_kit)
			{
				log::write("scope: gun kit %s + %s (%016llx)", sight.weapon, sight.optic, static_cast<unsigned long long>(kit));
				logged_kit = kit;
			}
			body::set_gun_kit(kit);
			gun_kit = kit;
		}
		optic_level_fov = sight.valid ? reticle_level_fov(sight.level_fov, sight.levels, static_cast<int>(std::size(sight.level_fov)), sight.selected, magnifier) : 0.0f;
		if (sight.valid && sight.selected > 0)
		{
			std::uint64_t id = 1469598103934665603ull; // FNV-1a over the gun's name and the level
			for (const char* c = sight.weapon; *c; ++c)
			{
				id = (id ^ static_cast<unsigned char>(*c)) * 1099511628211ull;
			}
			optic_id = (id ^ static_cast<std::uint64_t>(sight.selected)) * 1099511628211ull;
			std::uint64_t key = optic_id.load();
			for (const char* c = sight.optic; *c; ++c)
			{
				key = (key ^ static_cast<unsigned char>(*c)) * 1099511628211ull;
			}
			// The finder measures round the sight line and keeps the result in the gun's frame: a reading on the hip estimate
			// is no reading of the game's aim line (the M40A5's estimate ran 10 cm below its CL6X, through the action, and its
			// "eyepiece" there outlived the line's correction). One memory per line source.
			if (body::latest_weapon_points().sight_from_ads)
			{
				key = (key ^ 0xADu) * 1099511628211ull;
			}
			optic_key = key;
		}
		else
		{
			optic_id = 0;
			optic_key = 0;
		}
		// O1: the optic's measured eyepiece centre is its axis; the hip estimate of the line moves onto it, square to the line
		// and only by up to 5 mm (census 2026-12-04: ACOG 1.8-2.7 mm below the estimate, Compact 4x 3.8, PKA 1.8). The
		// stencil marks hands as well as the gun: a line that misses the optic (the SRS in a fake-hand hold, the glove in
		// front of the eye) measures something else, which must not drag the line away.
		{
			const body::weapon_points estimate = body::latest_weapon_points();
			float centre[3]{}, radius = 0.0f;
			bool axis = false;
			if (estimate.has_sight_estimate && eyepiece_measured(optic_key.load(), centre, radius))
			{
				const float dx = centre[0] - estimate.sight_estimate[0], dy = centre[1] - estimate.sight_estimate[1];
				axis = dx * dx + dy * dy < 0.005f * 0.005f;
				body::set_sight_axis_offset(axis, dx, dy);
			}
			if (!axis)
			{
				body::set_sight_axis_offset(false, 0.0f, 0.0f);
			}
		}
		optic_magnifier = magnifier;
		// O1: the held optic's record (the magnifier's when it is flipped in) gives the optic model its field and exit pupil.
		const weapon::optic_record* record = magnifier ? weapon::optic_by_key("magnifier") : (sight.valid && sight.optic[0] ? weapon::find_optic(sight.optic) : nullptr);
		optic_field = record ? record->field : 0.38f;
		optic_exit_pupil = record ? record->exit_pupil : 0.004f;
		if (sight.valid && sight.attachments_known)
		{
			weapon::set_zoom_mesh_card(record && record->zoom_card); // kept through a frame the sight state drops out
			optic_zoom_card = record && record->zoom_card;
		}
		optic_eye_relief = record ? record->eye_relief : 0.0f;
		const bool eyepiece_known = record && record->eyepiece_known != weapon::known::open && record->eyepiece > 0.0f && record->eyepiece_radius > 0.0f;
		optic_eyepiece = eyepiece_known ? record->eyepiece : default_eyepiece;
		optic_eyepiece_radius = eyepiece_known ? record->eyepiece_radius : default_eyepiece_radius;
		optic_eyepiece_known = eyepiece_known;
		last_record = record;
		last_place_valid = false;
		// #166: a night-vision or thermal sight shows its picture in its glass at any power, 1x included.
		const weapon::optic_vision vision = record && !magnifier ? record->vision : weapon::optic_vision::day;
		optic_vision = static_cast<int>(vision);
		if (vision != weapon::optic_vision::day && !aiming && sight.valid && sight.selected > 0)
		{
			at_hip = true;
		}
		if (at_hip)
		{
			zoom = (std::max)(hip_zoom, 1.0f);
			wanted = true;
		}
		last_sight = sight;
		last_at_hip = at_hip;
		scope_request next;
		next.at = now;
		next.magnification = zoom * store.real("scope_zoom", 1.0f);
		const body::weapon_points points = body::latest_weapon_points();
		if (store.boolean("scope", true) && wanted && points.has_sight && points.has_root
			&& now - points.at < weapon_fresh_ms && head.valid)
		{
			float direction[3];
			sight_direction(points, direction);
			const float off[2] = { perpendicular(head.eyes[0], points.sight_eye, direction), perpendicular(head.eyes[1], points.sight_eye, direction) };
			const int sighting = off[0] <= off[1] ? 0 : 1;
			const pose& eye = head.eyes[sighting];
			next.eye = sighting;
			// With the glass on, the picture is read by angle (the optic's glass or a virtual eyepiece): the wide render.
			const scope_math::lens& optic = store.boolean("scope_glass", true) ? glass_lens : magnifier_lens;
			const scope_math::plan plan = scope_math::plan_scope(eye, points.sight_eye, points.root_rotation, points.sight_direction, next.magnification, optic);
			// O2: the sighting eye in the optic's frame (off the line, and back from the exit pupil along it). O4: the exit pupil
			// sits the optic's eye relief behind its eyepiece (this gun's measured one, else the catalog's), not at the game's
			// eye point (10.5 cm behind the M39's ACOG, whose real eye relief is 3.8 cm).
			float pupil[3]{};
			optic_pupil(points, direction, pupil);
			const float to_point[3]{ pupil[0] - eye.position[0], pupil[1] - eye.position[1], pupil[2] - eye.position[2] };
			const optic_model::eye_place place{ off[sighting], 0.0f, to_point[0] * direction[0] + to_point[1] * direction[1] + to_point[2] * direction[2] };
			const optic_model::optic model{ next.magnification, optic_field.load(), (std::max)(optic_exit_pupil.load(), 0.01f * store.real("scope_eye_box", 1.5f)) };
			last_place = place;
			last_reach = optic_model::reach(model, place);
			last_place_valid = true;
			if (plan.valid && (!at_hip || last_reach > -hip_picture_margin))
			{
				next.active = true;
				next.relative = scope_math::relative_pose(rendered_eye, plan.camera);
				next.render_fov_y = plan.render_fov_y;
				// #158: the scope render looks along the scope camera, the gun's sight line (measured 2026-11-24 with the head
				// turned 25 degrees, pitched 10 and rolled 20: the picture follows the gun, not the eye; the 2026-11-20 reading
				// "keeps the eye's orientation" held only with the head straight). For the glass it reaches the line, in the
				// picture's own frame, plus the field stop around it (lens_math): a narrow, sharp render.
				if (&optic == &glass_lens)
				{
					const float* q = plan.camera.orientation;
					const float conj[4]{ -q[0], -q[1], -q[2], q[3] };
					const float t[3]{ 2 * (conj[1] * direction[2] - conj[2] * direction[1]), 2 * (conj[2] * direction[0] - conj[0] * direction[2]),
						2 * (conj[0] * direction[1] - conj[1] * direction[0]) };
					const float in_view[3]{ direction[0] + conj[3] * t[0] + (conj[1] * t[2] - conj[2] * t[1]),
						direction[1] + conj[3] * t[1] + (conj[2] * t[0] - conj[0] * t[2]), direction[2] + conj[3] * t[2] + (conj[0] * t[1] - conj[1] * t[0]) };
					const float reach = glass_picture_reach(in_view, next.magnification);
					if (reach > 0.0f && reach / optic.crop < 11.0f)
					{
						next.render_fov_y = 2.0f * std::atan(reach / optic.crop);
					}
				}
				next.crop = optic.crop;
				next.quad = plan.quad;
				next.quad_size = plan.quad_size;
			}
		}
		game_fov = game_fov_y;
		request = next;
	}

	float optic_power_now()
	{
		return optic_power.load(std::memory_order_relaxed);
	}

	float optic_level_fov_now()
	{
		return optic_level_fov.load(std::memory_order_relaxed);
	}

	std::uint64_t optic_id_now()
	{
		return optic_id.load(std::memory_order_relaxed);
	}

	std::uint64_t optic_key_now()
	{
		return optic_key.load(std::memory_order_relaxed);
	}

	std::uint64_t gun_kit_now()
	{
		return gun_kit.load(std::memory_order_relaxed);
	}

	bool optic_zoom_card_now()
	{
		return optic_zoom_card.load(std::memory_order_relaxed);
	}

	int optic_vision_now()
	{
		return optic_vision.load(std::memory_order_relaxed);
	}

	bool optic_is_magnifier_now()
	{
		return optic_magnifier.load(std::memory_order_relaxed);
	}

	float optic_field_now()
	{
		return optic_field.load(std::memory_order_relaxed);
	}

	float optic_exit_pupil_now()
	{
		return optic_exit_pupil.load(std::memory_order_relaxed);
	}

	float optic_eye_relief_now()
	{
		return optic_eye_relief.load(std::memory_order_relaxed);
	}

	void optic_pupil(const body::weapon_points& points, const float (&direction)[3], float (&pupil)[3])
	{
		for (int i = 0; i < 3; ++i)
		{
			pupil[i] = points.sight_eye[i];
		}
		const float relief = optic_eye_relief.load(std::memory_order_relaxed);
		float distance = 0.0f, radius = 0.0f, centre[3]{};
		const bool known = optic_eyepiece_now(distance, radius);
		if (!(relief > 0.0f) || !points.has_sight)
		{
			return;
		}
		if (points.has_root && eyepiece_measured(optic_key.load(std::memory_order_relaxed), centre, radius))
		{
			// The measured centre in the gun's frame: its distance ahead of the eye point along the line.
			const float* q = points.root_rotation;
			const float t[3]{ 2 * (q[1] * centre[2] - q[2] * centre[1]), 2 * (q[2] * centre[0] - q[0] * centre[2]), 2 * (q[0] * centre[1] - q[1] * centre[0]) };
			const float world[3]{ points.root[0] + centre[0] + q[3] * t[0] + (q[1] * t[2] - q[2] * t[1]),
				points.root[1] + centre[1] + q[3] * t[1] + (q[2] * t[0] - q[0] * t[2]), points.root[2] + centre[2] + q[3] * t[2] + (q[0] * t[1] - q[1] * t[0]) };
			distance = (world[0] - points.sight_eye[0]) * direction[0] + (world[1] - points.sight_eye[1]) * direction[1] + (world[2] - points.sight_eye[2]) * direction[2];
		}
		else if (!known)
		{
			return; // the stand-in eyepiece says nothing of where the exit pupil is
		}
		const float ahead = distance - relief;
		for (int i = 0; i < 3; ++i)
		{
			pupil[i] += direction[i] * ahead;
		}
	}

	bool optic_eyepiece_now(float& distance, float& radius)
	{
		distance = optic_eyepiece.load(std::memory_order_relaxed);
		radius = optic_eyepiece_radius.load(std::memory_order_relaxed);
		return optic_eyepiece_known.load(std::memory_order_relaxed);
	}

	std::string optic_report()
	{
		const weapon::optic_record* record{};
		optic_model::eye_place place{};
		float reach_now{};
		bool place_valid{};
		weapon::sight_state sight;
		scope_request r;
		{
			const std::lock_guard guard(lock);
			record = last_record;
			place = last_place;
			reach_now = last_reach;
			place_valid = last_place_valid;
			sight = last_sight;
			r = request;
		}
		const char* status[]{ "open", "assumed", "measured" };
		char text[3000];
		if (!record)
		{
			std::snprintf(text, sizeof(text), "optic none weapon=%s optic=%s selected=%d power=%.3f\n%s", sight.weapon, sight.optic[0] ? sight.optic : "none", sight.selected,
				optic_power_now(), lens_report().c_str());
			return text;
		}
		std::snprintf(text, sizeof(text),
			"optic %s (%s) kind=%d weapon=%s selected=%d power=%.3f nominal=%.2f/%s sp=%.2f field=%.3f exit_pupil=%.4f eyepiece=%.3f/%.4f/%s glass=%s/\"%s\""
			"\neye valid=%d off=%.4f behind=%.4f reach=%.4f picture=%d (margin %.3f)\n%s",
			record->key, record->name, static_cast<int>(record->kind), sight.weapon, sight.selected, optic_power_now(), record->power,
			status[static_cast<int>(record->power_known)], record->sp_power, record->field, record->exit_pupil, record->eyepiece, record->eyepiece_radius,
			status[static_cast<int>(record->eyepiece_known)], status[static_cast<int>(record->glass_known)], record->glass, place_valid ? 1 : 0, place.right,
			place.behind, reach_now, r.active ? 1 : 0, hip_picture_margin, lens_report().c_str());
		return text;
	}

	scope_request latest_scope_request()
	{
		const std::lock_guard guard(lock);
		return request;
	}

	std::string scope_report()
	{
		scope_request r;
		float game{}, hip{};
		weapon::sight_state sight;
		bool at_hip{};
		int learned_count{};
		{
			const std::lock_guard guard(lock);
			r = request;
			game = game_fov;
			hip = hip_fov;
			sight = last_sight;
			at_hip = last_at_hip;
			learned_count = learned.size();
		}
		char text[640];
		std::snprintf(text, sizeof(text),
			"scope game_fov=%.2f hip_fov=%.2f magnification=%.3f aiming=%d at_hip=%d active=%d eye=%d render_fov=%.2f quad=(%.3f %.3f %.3f) size=%.3f relative=(%.3f %.3f %.3f)"
			"\nsight weapon=%s level selected=%d current=%d type=%d learned=%d\n%s",
			game / degree, hip / degree, r.magnification, input::game_aiming() ? 1 : 0, at_hip ? 1 : 0, r.active ? 1 : 0, r.eye, r.render_fov_y / degree, r.quad.position[0],
			r.quad.position[1], r.quad.position[2], r.quad_size, r.relative.position[0], r.relative.position[1], r.relative.position[2], sight.weapon, sight.selected,
			sight.current, static_cast<int>(sight.selected_type), learned_count, scope_compose_report().c_str());
		return text;
	}
}
