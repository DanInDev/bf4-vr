// Checks getting out of a vehicle by hand (src/weapon/vehicle_exit, #180): a hand held out to its own side holds the
// interact key after half a second until its grip opens; hands on the wheel, crossed over, raised, untracked or with the
// panel open do not; the pose turns with the head's yaw.
#include <cmath>
#include <cstdio>

#include "weapon/vehicle_exit.hpp"

using namespace bfvr;
using namespace bfvr::weapon;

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

	// Head at (0, 1.2, 0) looking along -z (yaw 0): right is +x. Hands given as (right, up, forward) from the head.
	vehicle_exit_frame seat(v3 left, bool left_grip, v3 right, bool right_grip, float yaw = 0.0f)
	{
		vehicle_exit_frame frame;
		frame.seconds = 0.1f;
		frame.head_valid = true;
		frame.head = { 0.0f, 1.2f, 0.0f };
		frame.head_yaw = yaw;
		const float s = std::sin(yaw), c = std::cos(yaw);
		const v3 local[2] = { left, right };
		for (int hand = 0; hand < 2; ++hand)
		{
			// world = right * (c, 0, -s) + forward * (-s, 0, -c)
			const v3& l = local[hand];
			frame.hand[hand] = { l.x * c - l.z * s, 1.2f + l.y, -l.x * s - l.z * c };
			frame.hand_valid[hand] = true;
		}
		frame.grip[0] = left_grip;
		frame.grip[1] = right_grip;
		return frame;
	}

	const v3 wheel_left{ -0.17f, -0.35f, 0.40f };
	const v3 wheel_right{ 0.17f, -0.35f, 0.40f };
	const v3 left_door{ -0.50f, -0.30f, 0.10f };
	const v3 right_door{ 0.50f, -0.30f, 0.10f };

	int frames_until_exit(vehicle_exit& gesture, const vehicle_exit_frame& frame, int limit = 20)
	{
		for (int i = 1; i <= limit; ++i)
		{
			if (gesture.update(frame).exit)
			{
				return i;
			}
		}
		return -1;
	}

	void test_door()
	{
		vehicle_exit gesture;
		expect(frames_until_exit(gesture, seat(left_door, true, wheel_right, true)) == 5, "the left hand at the door: out after half a second");
		const vehicle_exit_result held = gesture.update(seat(wheel_left, true, wheel_right, true));
		expect(held.exit && held.hand == 0, "the exit holds while the grip does, wherever the hand goes");
		expect(!gesture.update(seat(wheel_left, false, wheel_right, true)).exit, "the grip opens: the key is let go");
		expect(!gesture.update(seat(wheel_left, true, wheel_right, true)).exit, "closing it again on the wheel is no exit");

		vehicle_exit right;
		expect(frames_until_exit(right, seat(wheel_left, true, right_door, true)) == 5, "the right hand out to the right works the same");
	}

	void test_not_an_exit()
	{
		vehicle_exit gesture;
		expect(frames_until_exit(gesture, seat(wheel_left, true, wheel_right, true), 50) == -1, "both hands on the wheel never leave the car");
		expect(frames_until_exit(gesture, seat(left_door, false, wheel_right, true), 50) == -1, "a hand out with its grip open does nothing");
		expect(frames_until_exit(gesture, seat(wheel_left, true, v3{ -0.50f, -0.30f, 0.10f }, true), 50) == -1,
			"the right hand crossed over to the left side is not its door");
		expect(frames_until_exit(gesture, seat(v3{ -0.50f, 0.30f, 0.10f }, true, wheel_right, true), 50) == -1, "a raised hand (a wave) is not");
		expect(frames_until_exit(gesture, seat(v3{ -0.50f, -0.30f, -0.60f }, true, wheel_right, true), 50) == -1, "far behind the head is not");
		expect(frames_until_exit(gesture, seat(v3{ -0.30f, -0.30f, 0.10f }, true, wheel_right, true), 50) == -1, "30 cm out (a wide wheel grip) is not");

		vehicle_exit brushed;
		for (int i = 0; i < 4; ++i)
		{
			expect(!brushed.update(seat(left_door, true, wheel_right, true)).exit, "under half a second at the door: still seated");
		}
		expect(!brushed.update(seat(wheel_left, true, wheel_right, true)).exit, "back on the wheel");
		expect(frames_until_exit(brushed, seat(left_door, true, wheel_right, true)) == 5, "the hold starts again after the hand came back");

		vehicle_exit busy;
		vehicle_exit_frame frame = seat(left_door, true, wheel_right, true);
		frame.busy = true;
		expect(frames_until_exit(busy, frame, 50) == -1, "the panel open: no exit");
		frame = seat(left_door, true, wheel_right, true);
		frame.hand_valid[0] = false;
		expect(frames_until_exit(busy, frame, 50) == -1, "an untracked hand: no exit");
	}

	void test_turned_head()
	{
		// Turned 90 degrees left: the left door is still to the left of the head.
		vehicle_exit gesture;
		expect(frames_until_exit(gesture, seat(left_door, true, wheel_right, true, 1.5708f)) == 5, "the pose turns with the head");
	}

	void test_button()
	{
		// The left Y held 0.3 s gets out with the hands on the wheel; held until it is let go; a tap does nothing.
		vehicle_exit gesture;
		vehicle_exit_frame frame = seat(wheel_left, true, wheel_right, true);
		frame.button = true;
		expect(frames_until_exit(gesture, frame) == 3, "the left Y held 0.3 s gets out");
		frame.button = true;
		expect(gesture.update(frame).exit, "held while the button is");
		frame.button = false;
		expect(!gesture.update(frame).exit, "let go: the key comes up");
		vehicle_exit tap;
		frame.button = true;
		tap.update(frame);
		frame.button = false;
		for (int i = 0; i < 10; ++i)
		{
			expect(!tap.update(frame).exit, "a tap does not get out");
		}
	}
}

int main()
{
	test_door();
	test_not_an_exit();
	test_turned_head();
	test_button();
	if (failures)
	{
		std::printf("%d failure(s)\n", failures);
		return 1;
	}
	std::printf("vehicle_exit: all checks passed\n");
	return 0;
}
