#pragma once

namespace FineZoom3
{
	struct Settings;
	bool InstallInputHandler();
	bool HandleScrollWheel(bool a_wheelDown);
	bool IsPlayerAiming();
	bool CanApplyZoomSettings(const Settings& a_settings);
	void RefreshZoomSettings();
	void ResetZoomState();
}
