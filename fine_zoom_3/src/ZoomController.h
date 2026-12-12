#pragma once

#include "AimPose.h"
#include "Settings.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace ReFinedZoom
{
	class ProfileZoomMemory
	{
	public:
		void Remember(const std::string& a_profile, float a_multiplier, bool a_enabled)
		{
			if (a_profile.empty() || !a_enabled) {
				return;
			}
			const auto found = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) {
				return SameProfileName(entry.name, a_profile);
			});
			if (found == entries.end()) {
				entries.push_back({ a_profile, a_multiplier });
			} else {
				found->multiplier = a_multiplier;
			}
		}

		float Select(const std::string& a_profile, float a_original, float a_minimum, float a_maximum, bool a_enabled) const
		{
			const auto found = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) {
				return SameProfileName(entry.name, a_profile);
			});
			if (a_enabled && found != entries.end()) {
				return std::clamp(found->multiplier, a_minimum, a_maximum);
			}
			return a_original < a_minimum || a_original > a_maximum ? a_minimum : a_original;
		}

		void Forget(const std::string& a_profile)
		{
			std::erase_if(entries, [&](const auto& entry) { return SameProfileName(entry.name, a_profile); });
		}

		void Clear() { entries.clear(); }

	private:
		struct Entry
		{
			std::string name;
			float multiplier;
		};
		std::vector<Entry> entries;
	};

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

	bool InstallInputHandler();
	bool HandleScrollWheel(bool a_wheelDown);
	bool IsAimPoseActive();
	bool IsAimPoseExiting();
	AimPose CurrentAimPose();
	bool CanApplyZoomSettings(const Settings& a_settings);
	void RefreshZoomSettings(bool a_profileChanged = false);
	void SetRememberZoomLevel(bool a_enabled);
	void ForgetProfileZoom(const std::string& a_profile);
	void RefreshModelFov();
	void ResetZoomState();
}
