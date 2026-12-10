#pragma once

#include <cmath>

namespace FineZoom3
{
	inline bool RestoreOwnedModelFov(bool a_adjusted, bool a_captured, float a_original, float a_last,
		float* a_current, float a_tolerance)
	{
		if (!a_adjusted || !a_captured) {
			return true;
		}
		if (!a_current) {
			return false;
		}
		if (std::abs(*a_current - a_last) <= a_tolerance) {
			*a_current = a_original;
		}
		return true;
	}

	struct Settings;
	bool InstallInputHandler();
	bool HandleScrollWheel(bool a_wheelDown);
	bool IsPlayerAiming();
	bool CanApplyZoomSettings(const Settings& a_settings);
	void RefreshZoomSettings();
	void RefreshModelFov();
	void ResetZoomState();
}
