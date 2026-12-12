#pragma once

namespace ReFinedZoom
{
	float AimTransitionFraction(float a_elapsedSeconds, float a_durationSeconds);
	double AimPoseTime();

	struct AimPose
	{
		float offsetX{ 0.0F };
		float offsetY{ 0.0F };
		float offsetZ{ 0.0F };
		float pitch{ 0.0F };
		float yaw{ 0.0F };
		float roll{ 0.0F };
		bool operator==(const AimPose&) const = default;
	};

	class AimPoseTransition
	{
	public:
		AimPose Current(double a_now) const;
		void SetTarget(const AimPose& a_target, double a_now, float a_duration);
		void UpdateTarget(const AimPose& a_target);
		bool Finished(double a_now) const;

	private:
		AimPose from{};
		AimPose target{};
		double start{ 0.0 };
		float duration{ 0.0F };
	};
}
