#pragma once

#include <cmath>

namespace FineZoom3
{
	enum class SeeThroughScopesAction
	{
		kNone,
		kPrevent,
		kRestore
	};

	inline SeeThroughScopesAction GetSeeThroughScopesAction(
		bool a_sighted, bool a_enabled, bool& a_wasSighted, bool& a_wasEnabled)
	{
		auto action = SeeThroughScopesAction::kNone;
		if (a_sighted) {
			if (!a_wasSighted && !a_enabled) {
				action = SeeThroughScopesAction::kPrevent;
			} else if (a_wasSighted && a_enabled != a_wasEnabled) {
				action = a_enabled ? SeeThroughScopesAction::kRestore : SeeThroughScopesAction::kPrevent;
			}
		}
		a_wasSighted = a_sighted;
		a_wasEnabled = a_enabled;
		return action;
	}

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
