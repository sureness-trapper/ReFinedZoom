#pragma once

#include <cstdio>
#include <cstring>

namespace ReFinedZoom
{
	struct AimPose;
}

namespace ReFinedZoom::PluginUI
{
	inline constexpr const char* kZoomLimitFormat = "%.3f";

	inline void NormalizeEditedZoomLimits(float& a_minimum, float& a_maximum, bool a_minimumEdited)
	{
		if (a_minimum <= a_maximum) {
			return;
		}
		char minimumText[64];
		char maximumText[64];
		std::snprintf(minimumText, sizeof(minimumText), kZoomLimitFormat, a_minimum);
		std::snprintf(maximumText, sizeof(maximumText), kZoomLimitFormat, a_maximum);
		if (std::strcmp(minimumText, maximumText) == 0) {
			if (a_minimumEdited) {
				a_minimum = a_maximum;
			} else {
				a_maximum = a_minimum;
			}
		}
	}

	// Registers the plugin UI with F4SE Menu Framework; call from kPostLoad.
	void Register();
	void RegisterWeaponEvents();
	void GameLoaded(bool a_reloadProfiles);
	// Runs queued UI commands; call on the game thread every frame.
	void ProcessPending();
	void UpdateZoomRepeats();
	void CancelZoomRepeats();
	void UpdateRotation(bool a_active, const AimPose& a_pose);
	void Reset();
}
