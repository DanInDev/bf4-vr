#include "weapon/two_hand.hpp"

#include <algorithm>
#include <cmath>

#include "body/arm_ik.hpp"

namespace bfvr::weapon
{
	namespace
	{
		using body::ik::quat;
		using body::ik::vec3;

		vec3 to_vec(const float (&v)[3])
		{
			return { v[0], v[1], v[2] };
		}

		quat to_quat(const float (&q)[4])
		{
			return body::ik::normalize(quat{ q[0], q[1], q[2], q[3] });
		}

		void store(quat q, float (&out)[4])
		{
			out[0] = q.x;
			out[1] = q.y;
			out[2] = q.z;
			out[3] = q.w;
		}

		// Normalised linear blend on the shorter arc; plenty for blending over a tenth of a second.
		quat blend(quat a, quat b, float t)
		{
			const float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
			const float s = d < 0 ? -1.0f : 1.0f;
			return body::ik::normalize(quat{ a.x + (s * b.x - a.x) * t, a.y + (s * b.y - a.y) * t, a.z + (s * b.z - a.z) * t, a.w + (s * b.w - a.w) * t });
		}
	}

	bool on_handguard(const stereo::pose& gun, const float (&off_hand)[3], const two_hand_config& config)
	{
		const vec3 barrel = body::ik::rotate(to_quat(gun.orientation), { 0, 0, -1 });
		const vec3 offset = to_vec(off_hand) - to_vec(gun.position);
		const float along = body::ik::dot(offset, barrel);
		if (along < config.grab_near || along > config.grab_far)
		{
			return false;
		}
		return body::ik::length(offset - barrel * along) <= config.grab_reach;
	}

	two_hand_output two_hand_grip::update_pistol(const two_hand_input& input)
	{
		const quat one_handed = to_quat(input.gun.orientation);
		const quat off = to_quat(input.off_orientation);
		const float separation = body::ik::length(to_vec(input.off_hand) - to_vec(input.gun.position));
		const bool cup = input.tracked && separation <= config_.cup_reach;
		const bool pressed = input.grip && !last_grip_;
		last_grip_ = input.grip;
		const bool trigger_was_down = trigger_down_;
		trigger_down_ = trigger_down_ ? input.trigger > config_.trigger_release : input.trigger >= config_.trigger_press;
		if (!held_ && pressed && cup && !input.busy)
		{
			store(body::ik::normalize(body::ik::conjugate(off) * one_handed), off_to_gun_);
			held_ = true;
			held_as_pistol_ = true;
		}
		untracked_ = held_ && !input.tracked ? untracked_ + std::max(input.seconds, 0.0f) : 0.0f;
		if (held_ && (!input.grip || input.busy || untracked_ > config_.release_grace))
		{
			held_ = false;
		}
		if (held_ && input.tracked)
		{
			// Each hand says where the gun points (the off hand through its pose at the grab); the two shake
			// independently, so their blend is steadier than either.
			const quat from_off = body::ik::normalize(off * to_quat(off_to_gun_));
			store(blend(one_handed, from_off, std::clamp(config_.pistol_share, 0.0f, 1.0f)), two_handed_);
		}
		const float rate = config_.blend_time > 0 ? std::max(input.seconds, 0.0f) / config_.blend_time : 1.0f;
		weight_ = std::clamp(weight_ + (held_ ? rate : -rate), 0.0f, 1.0f);
		two_hand_output output;
		output.held = held_;
		output.weight = weight_;
		output.claim_grip = held_ || (cup && !input.busy);
		output.claim_trigger = held_;
		output.toggle_accessory = held_ && trigger_down_ && !trigger_was_down;
		store(weight_ > 0 ? blend(one_handed, to_quat(two_handed_), weight_) : one_handed, output.rotation);
		return output;
	}

	two_hand_output two_hand_grip::update(const two_hand_input& input)
	{
		if (held_ && input.pistol != held_as_pistol_)
		{
			held_ = false; // the gun in hand changed kind under the hold (a weapon switch): let go, take it afresh
		}
		if (input.magazine_hold || held_on_magazine_)
		{
			return update_magazine(input);
		}
		if (input.pistol)
		{
			return update_pistol(input);
		}
		const quat one_handed = to_quat(input.gun.orientation);
		const vec3 line = to_vec(input.off_hand) - to_vec(input.gun.position);
		const float separation = body::ik::length(line);
		const bool pressed = input.grip && !last_grip_;
		last_grip_ = input.grip;
		const bool trigger_was_down = trigger_down_;
		trigger_down_ = trigger_down_ ? input.trigger > config_.trigger_release : input.trigger >= config_.trigger_press;

		if (!held_ && pressed && input.tracked && !input.busy && on_handguard(input.gun, input.off_hand, config_))
		{
			// Remember the hand line in the gun hand's axes: the gun keeps its pose at the grab and
			// from then on turns with the line.
			const vec3 local = body::ik::rotate(body::ik::conjugate(one_handed), line * (1.0f / separation));
			line_in_gun_[0] = local.x;
			line_in_gun_[1] = local.y;
			line_in_gun_[2] = local.z;
			held_ = true;
			held_as_pistol_ = false;
		}
		untracked_ = held_ && !input.tracked ? untracked_ + std::max(input.seconds, 0.0f) : 0.0f;
		if (held_ && (!input.grip || input.busy || untracked_ > config_.release_grace))
		{
			held_ = false;
		}

		if (input.tracked && separation >= config_.min_separation && (held_ || weight_ > 0))
		{
			if (config_.lock)
			{
				// An off hand pulled back past the grip (still gripping) says nothing about the barrel: the
				// gun keeps the last two-handed direction rather than swinging round towards the player.
				if (body::ik::dot(line, body::ik::rotate(one_handed, { 0, 0, -1 })) >= config_.grab_near)
				{
					// The barrel through the gun hand, parallel to the hand line once the off hand's place
					// beside the barrel is taken out; that place turns with the gun, so settle it twice.
					quat rotation = one_handed;
					for (int pass = 0; pass < 3; ++pass)
					{
						const vec3 beside = body::ik::rotate(rotation, { input.support_offset[0], input.support_offset[1], 0 });
						const vec3 along = line - beside;
						if (body::ik::length(along) < config_.min_separation)
						{
							break;
						}
						rotation = body::ik::normalize(body::ik::from_to(body::ik::rotate(rotation, { 0, 0, -1 }), body::ik::normalize(along)) * rotation);
					}
					store(rotation, two_handed_);
				}
			}
			else
			{
				const vec3 remembered = body::ik::rotate(one_handed, to_vec(line_in_gun_));
				store(body::ik::normalize(body::ik::from_to(remembered, line * (1.0f / separation)) * one_handed), two_handed_);
			}
		}

		const float rate = config_.blend_time > 0 ? std::max(input.seconds, 0.0f) / config_.blend_time : 1.0f;
		weight_ = std::clamp(weight_ + (held_ ? rate : -rate), 0.0f, 1.0f);

		two_hand_output output;
		output.held = held_;
		output.weight = weight_;
		output.claim_grip = held_ || (input.tracked && !input.busy && on_handguard(input.gun, input.off_hand, config_));
		output.claim_trigger = held_;
		output.toggle_accessory = held_ && trigger_down_ && !trigger_was_down;
		store(weight_ > 0 ? blend(one_handed, to_quat(two_handed_), weight_) : one_handed, output.rotation);
		return output;
	}

	two_hand_output two_hand_grip::update_magazine(const two_hand_input& input)
	{
		const quat one_handed = to_quat(input.gun.orientation);
		const quat off = to_quat(input.off_orientation);
		last_grip_ = input.grip;
		const bool trigger_was_down = trigger_down_;
		trigger_down_ = trigger_down_ ? input.trigger > config_.trigger_release : input.trigger >= config_.trigger_press;
		if (input.magazine_hold && !held_on_magazine_)
		{
			// A handguard hold that slid onto the magazine starts afresh from the gun's pose now: no jump.
			store(body::ik::normalize(body::ik::conjugate(off) * one_handed), off_to_gun_);
			held_ = held_on_magazine_ = true;
			held_as_pistol_ = false;
		}
		untracked_ = held_ && !input.tracked ? untracked_ + std::max(input.seconds, 0.0f) : 0.0f;
		if (!input.magazine_hold || untracked_ > config_.release_grace)
		{
			held_ = held_on_magazine_ = false;
		}
		if (held_ && input.tracked)
		{
			const quat from_off = body::ik::normalize(off * to_quat(off_to_gun_));
			store(blend(one_handed, from_off, std::clamp(config_.magazine_share, 0.0f, 1.0f)), two_handed_);
		}
		const float rate = config_.blend_time > 0 ? std::max(input.seconds, 0.0f) / config_.blend_time : 1.0f;
		weight_ = std::clamp(weight_ + (held_ ? rate : -rate), 0.0f, 1.0f);
		two_hand_output output;
		output.held = held_;
		output.weight = weight_;
		output.claim_grip = held_;
		output.claim_trigger = held_;
		output.toggle_accessory = held_ && trigger_down_ && !trigger_was_down;
		store(weight_ > 0 ? blend(one_handed, to_quat(two_handed_), weight_) : one_handed, output.rotation);
		return output;
	}

	void two_hand_grip::reset()
	{
		*this = two_hand_grip(config_);
	}

	void drawn_barrel_rotation(const float (&root_rotation)[4], float (&rotation)[4], const float* sight_direction)
	{
		// root * (180 degrees about y): -z of the result is +z of the root; with a sight line, first
		// turned from the barrel onto it (in Wep_Root axes).
		body::ik::quat onto_sight{};
		if (sight_direction)
		{
			onto_sight = body::ik::from_to({ 0, 0, 1 }, { sight_direction[0], sight_direction[1], sight_direction[2] });
		}
		const body::ik::quat turned = body::ik::normalize(to_quat(root_rotation) * onto_sight * body::ik::quat{ 0, 1, 0, 0 });
		rotation[0] = turned.x;
		rotation[1] = turned.y;
		rotation[2] = turned.z;
		rotation[3] = turned.w;
	}

	void sight_offset(const float (&eye)[3], const float (&sight_eye)[3], const float (&direction)[3], float& off, float& along)
	{
		float v[3];
		along = 0.0f;
		for (int axis = 0; axis < 3; ++axis)
		{
			v[axis] = eye[axis] - sight_eye[axis];
			along += v[axis] * direction[axis];
		}
		float squared = 0.0f;
		for (int axis = 0; axis < 3; ++axis)
		{
			const float d = v[axis] - along * direction[axis];
			squared += d * d;
		}
		off = std::sqrt(squared);
	}

	bool eye_behind_sight(const float (&eye)[3], const float (&sight_eye)[3], const float (&direction)[3], float max_offset, float max_behind, float max_ahead)
	{
		float off = 0.0f, along = 0.0f;
		sight_offset(eye, sight_eye, direction, off, along);
		return along >= -max_behind && along <= max_ahead && off <= max_offset;
	}

	bool eye_in_lens_cone(const float (&eye)[3], const float (&sight_eye)[3], const float (&direction)[3], float lens_ahead, float tan_half_angle,
		float lens_radius, float max_distance)
	{
		float off = 0.0f, along = 0.0f;
		sight_offset(eye, sight_eye, direction, off, along);
		const float behind_lens = lens_ahead - along;
		return behind_lens > 0.0f && behind_lens <= max_distance && off <= lens_radius + std::fmax(tan_half_angle, 0.0f) * behind_lens;
	}

	sight_dot_view sight_dot_for_eye(const float (&eye)[3], const float (&sight_eye)[3], const float (&direction)[3], float lens_radius, float max_behind,
		float max_ahead, float distance)
	{
		sight_dot_view view;
		float off = 0.0f, along = 0.0f;
		sight_offset(eye, sight_eye, direction, off, along);
		view.visible = off <= lens_radius && along >= -max_behind && along <= max_ahead;
		for (int axis = 0; axis < 3; ++axis)
		{
			view.point[axis] = eye[axis] + direction[axis] * distance;
		}
		return view;
	}

	bool sight_ads_latch::update(bool within_enter, bool within_leave, float seconds, float hold)
	{
		if (!aiming_)
		{
			aiming_ = within_enter;
			outside_ = 0.0f;
			return aiming_;
		}
		outside_ = within_leave ? 0.0f : outside_ + seconds;
		if (outside_ > hold)
		{
			aiming_ = false;
			outside_ = 0.0f;
		}
		return aiming_;
	}

	void sight_ads_latch::reset()
	{
		aiming_ = false;
		outside_ = 0.0f;
	}

	void converged_aim(const float (&origin)[3], const float (&grip)[3], const float (&rotation)[4], float convergence, float (&direction)[3])
	{
		const vec3 barrel = body::ik::rotate(to_quat(rotation), { 0, 0, -1 });
		const vec3 target = to_vec(grip) + barrel * std::max(convergence, 0.5f);
		const vec3 aim = body::ik::normalize(target - to_vec(origin));
		direction[0] = aim.x;
		direction[1] = aim.y;
		direction[2] = aim.z;
	}
}
