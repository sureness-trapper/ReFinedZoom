#include "AimPose.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace ReFinedZoom
{
	float AimTransitionFraction(float a_elapsedSeconds, float a_durationSeconds)
	{
		if (!std::isfinite(a_durationSeconds) || a_durationSeconds <= 0.0F) {
			return 1.0F;
		}
		return std::clamp(a_elapsedSeconds / a_durationSeconds, 0.0F, 1.0F);
	}

	double AimPoseTime()
	{
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	AimPose AimPoseTransition::Current(double a_now) const
	{
		const float fraction = AimTransitionFraction(static_cast<float>(a_now - start), duration);
		return {
			std::lerp(from.offsetX, target.offsetX, fraction),
			std::lerp(from.offsetY, target.offsetY, fraction),
			std::lerp(from.offsetZ, target.offsetZ, fraction),
			std::lerp(from.pitch, target.pitch, fraction),
			std::lerp(from.yaw, target.yaw, fraction),
			std::lerp(from.roll, target.roll, fraction)
		};
	}

	void AimPoseTransition::SetTarget(const AimPose& a_target, double a_now, float a_duration)
	{
		if (a_target == target) {
			return;
		}
		from = Current(a_now);
		target = a_target;
		start = a_now;
		duration = a_duration;
	}

	void AimPoseTransition::UpdateTarget(const AimPose& a_target)
	{
		target = a_target;
	}

	bool AimPoseTransition::Finished(double a_now) const
	{
		return AimTransitionFraction(static_cast<float>(a_now - start), duration) >= 1.0F;
	}
}
