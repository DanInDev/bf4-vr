#include "weapon/vehicle_exit.hpp"

#include <cmath>

namespace bfvr::weapon
{
	bool vehicle_exit::reaching_out(const vehicle_exit_frame& frame, int hand) const
	{
		if (!frame.head_valid || !frame.hand_valid[hand])
		{
			return false;
		}
		const float s = std::sin(frame.head_yaw), c = std::cos(frame.head_yaw);
		const v3& at = frame.hand[hand];
		const float dx = at.x - frame.head.x, dy = at.y - frame.head.y, dz = at.z - frame.head.z;
		const float forward = -dx * s - dz * c;
		const float right = dx * c - dz * s;
		const float out = hand == 0 ? -right : right;
		return out >= config_.min_out && dy <= config_.max_up && dy >= config_.min_down && forward >= config_.min_forward
			&& forward <= config_.max_forward;
	}

	void vehicle_exit::reset()
	{
		hand_ = -1;
		held_ = 0.0f;
		exiting_ = false;
	}

	vehicle_exit_result vehicle_exit::update(const vehicle_exit_frame& frame)
	{
		vehicle_exit_result result;
		if (exiting_)
		{
			// Held for as long as the grip is, wherever the hand goes (the game may need a held key).
			if (hand_ >= 0 && frame.grip[hand_])
			{
				result.exit = true;
				result.hand = hand_;
				result.progress = 1.0f;
				return result;
			}
			reset();
		}
		if (frame.busy)
		{
			reset();
			return result;
		}
		if (hand_ >= 0 && !(frame.grip[hand_] && reaching_out(frame, hand_)))
		{
			hand_ = -1;
			held_ = 0.0f;
		}
		if (hand_ < 0)
		{
			for (int hand = 0; hand < 2; ++hand)
			{
				if (frame.grip[hand] && reaching_out(frame, hand))
				{
					hand_ = hand;
					held_ = 0.0f;
					break;
				}
			}
		}
		if (hand_ < 0)
		{
			return result;
		}
		held_ += frame.seconds;
		result.hand = hand_;
		result.progress = std::fmin(1.0f, held_ / config_.hold_seconds);
		if (held_ >= config_.hold_seconds)
		{
			exiting_ = true;
			result.exit = true;
		}
		return result;
	}
}
