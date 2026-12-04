#pragma once

#include <cmath>

#include "body/arm_ik.hpp"

// Which hand pose rule applies, engine-free (body/arm_pose takes the result). Tested by tests/hand_rules_test.cpp.
namespace bfvr::body::hand_rules
{
	// #68: the gun hand (hand 1) takes the gun grip as you hold the controller (gun_hand_pose neutral) while the off
	// hand carries the gun (carrier 0), or while it holds the hand grenade or the C4 detonator (item, with the gun
	// hand carrying the weapon bone). Needs the grip measured once (has_grip).
	inline bool gun_hand_controller_grip(int hand, int carrier, bool gun_hand_carries, bool item, bool neutral, bool has_grip)
	{
		return hand == 1 && neutral && has_grip && (carrier == 0 || (gun_hand_carries && item));
	}

	// #136: the empty wrist's turn in the controller's axes (+x right, +y up, ray along -z), applied before the
	// pistol-grip hold. Settings empty_hand_yaw, _pitch, _turn, in degrees for the right hand (hand 1); the left hand
	// (hand 0) is its mirror image, so yaw and roll change sign. Yaw +: the hand's front turns in, towards the other
	// hand; pitch +: it tilts up; roll +: the thumb turns in, towards the torso.
	inline ik::quat empty_wrist(int hand, float yaw_degrees, float pitch_degrees, float roll_degrees)
	{
		constexpr float half_radians = 0.5f * 0.017453293f;
		const float side = hand == 1 ? 1.0f : -1.0f;
		const float yaw = side * yaw_degrees * half_radians;
		const float pitch = pitch_degrees * half_radians;
		const float roll = side * roll_degrees * half_radians;
		const ik::quat about_y{ 0, std::sin(yaw), 0, std::cos(yaw) };
		const ik::quat about_x{ std::sin(pitch), 0, 0, std::cos(pitch) };
		const ik::quat about_z{ 0, 0, std::sin(roll), std::cos(roll) };
		const auto times = [](ik::quat a, ik::quat b) {
			return ik::quat{ a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
				a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
		};
		return times(times(about_y, about_x), about_z);
	}
}
