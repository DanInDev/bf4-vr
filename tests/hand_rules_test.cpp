// Checks which hand pose rule applies (src/body/hand_rules, #68).
#include <cmath>
#include <cstdio>

#include "body/hand_rules.hpp"

using namespace bfvr::body::hand_rules;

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
}

int main()
{
	// hand, carrier, gun_hand_carries, item, neutral, has_grip
	expect(gun_hand_controller_grip(1, 0, false, false, true, true), "the off hand carries the gun: the gun hand takes the controller grip");
	expect(gun_hand_controller_grip(1, 1, true, true, true, true), "a grenade or the C4 detonator in the gun hand: the controller grip");
	expect(!gun_hand_controller_grip(1, 1, true, false, true, true), "a gun (or a launcher such as the M320) in the gun hand: its own hold");
	expect(!gun_hand_controller_grip(1, 1, false, true, true, true), "the item flag alone, without the gun hand carrying the weapon bone: no change");
	expect(!gun_hand_controller_grip(0, 0, false, false, true, true), "never the off hand");
	expect(!gun_hand_controller_grip(1, 0, false, false, false, true), "gun_hand_pose animated: the game's hold");
	expect(!gun_hand_controller_grip(1, 0, false, false, true, false), "no grip measured yet: the game's hold");
	// #136: the empty wrist turn.
	const auto near = [](float a, float b) { return a > b - 1e-4f && a < b + 1e-4f; };
	const auto rotate = [](bfvr::body::ik::quat q, float x, float y, float z) {
		// v' = v + 2w (u x v) + 2 u x (u x v)
		const float tx = 2 * (q.y * z - q.z * y), ty = 2 * (q.z * x - q.x * z), tz = 2 * (q.x * y - q.y * x);
		return bfvr::body::ik::vec3{ x + q.w * tx + (q.y * tz - q.z * ty), y + q.w * ty + (q.z * tx - q.x * tz), z + q.w * tz + (q.x * ty - q.y * tx) };
	};
	const float s40 = std::sin(40.0f * 0.017453293f), c40 = std::cos(40.0f * 0.017453293f);
	const auto right_roll = empty_wrist(1, 0, 0, 80);
	expect(near(right_roll.z, s40) && near(right_roll.w, c40) && near(right_roll.x, 0) && near(right_roll.y, 0), "roll alone: the right hand's old turn about the ray");
	const auto left_roll = empty_wrist(0, 0, 0, 80);
	expect(near(left_roll.z, -s40) && near(left_roll.w, c40), "roll alone: the left hand mirrored");
	const auto none = empty_wrist(1, 0, 0, 0);
	expect(near(none.w, 1) && near(none.x, 0) && near(none.y, 0) && near(none.z, 0), "no turn: identity");
	expect(rotate(empty_wrist(1, 30, 0, 0), 0, 0, -1).x < -0.4f, "yaw +: the right hand's front turns in (to the left)");
	expect(rotate(empty_wrist(0, 30, 0, 0), 0, 0, -1).x > 0.4f, "yaw +: the left hand's front turns in (to the right)");
	expect(rotate(empty_wrist(1, 0, 30, 0), 0, 0, -1).y > 0.4f && rotate(empty_wrist(0, 0, 30, 0), 0, 0, -1).y > 0.4f, "pitch +: both fronts tilt up");
	const auto ray = rotate(empty_wrist(1, 0, 0, 90), 0, 0, -1);
	expect(near(ray.x, 0) && near(ray.y, 0) && near(ray.z, -1), "roll keeps the ray");
	if (failures == 0)
	{
		std::printf("hand_rules: all tests passed\n");
	}
	return failures == 0 ? 0 : 1;
}
