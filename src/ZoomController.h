#pragma once

#include "AimPose.h"
#include "Settings.h"

#include "RE/N/NiPoint3.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

namespace ReFinedZoom
{
	class ZoomHoldRepeat
	{
	public:
		using Clock = std::chrono::steady_clock;

		void Start(Clock::time_point a_now)
		{
			active = true;
			next = a_now + std::chrono::milliseconds{ 100 };
		}

		bool Update(Clock::time_point a_now, bool a_held)
		{
			if (!a_held) {
				active = false;
			}
			if (!active || a_now < next) {
				return false;
			}
			next = a_now + std::chrono::milliseconds{ 100 };
			return true;
		}

		bool Active() const { return active; }
		void Stop() { active = false; }

	private:
		Clock::time_point next{};
		bool active{ false };
	};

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
		bool a_sighted, bool a_enabled, bool& a_wasSighted, bool& a_wasEnabled,
		bool a_sightedStateEntered = false)
	{
		auto action = SeeThroughScopesAction::kNone;
		if (a_sighted) {
			if (!a_enabled && (!a_wasSighted || a_sightedStateEntered)) {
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
	bool HandleZoomStep(bool a_zoomOut);
	// Returns the equipped weapon's unmodified sighted camera offset, if it has zoom data.
	bool ReadEquippedCameraOffset(RE::NiPoint3& a_offset);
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
