#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace ReFinedZoom
{
	struct ProfileForm
	{
		std::string plugin;
		std::uint32_t localId{ 0 };
	};

	struct ProfileWeaponRule
	{
		// An invalid (empty) weapon matches any weapon, subject to the other requirements.
		ProfileForm weapon;
		std::vector<ProfileForm> attachments;
		// Keyword editor IDs the weapon must have; empty means no keyword constraint.
		std::vector<std::string> keywords;
	};

	struct Settings
	{
		float zoomStep{ 0.5F };
		float minZoomRatio{ 1.0F };
		float maxZoomRatio{ 1.0F };
		float offsetX{ 0.0F };
		float offsetY{ 0.0F };
		float offsetZ{ 0.0F };
		float yaw{ 0.0F };
		float pitch{ 0.0F };
		float roll{ 0.0F };
		bool staticOptics{ true };
		bool absoluteZoomLimits{ false };
		// False: the offset is added to the weapon's sighted camera offset.
		// True: the offset replaces it, placing the camera at an absolute position.
		bool absoluteOffset{ false };
		bool seeThroughScopes{ true };
		bool rememberZoomLevel{ false };
		bool powerArmorOnly{ false };
		int layer{ 0 };
		int priority{ 0 };
		std::vector<ProfileWeaponRule> weaponRules;
	};

	// Default skeleton bone the aim-pose rotation helper is inserted above.
	inline constexpr const char* kDefaultRotationBone = "Chest";

	// Machine-wide settings stored in refined_zoom.json, separate from profiles.
	struct GlobalConfig
	{
		bool debugLogging{ false };
		std::string rotationBone{ kDefaultRotationBone };
	};

	inline bool ValidProfileForm(const ProfileForm& a_form)
	{
		return !a_form.plugin.empty() && a_form.plugin.size() <= 255 && a_form.localId <= 0xFFFFFF &&
			std::all_of(a_form.plugin.begin(), a_form.plugin.end(), [](unsigned char c) {
				return c >= 32 && c != 127 && c != '"' && c != '\\' && c != '/' &&
					c != ':' && c != '*' && c != '?' && c != '<' && c != '>' && c != '|';
			});
	}

	inline bool ValidSettings(const Settings& a_settings)
	{
		const auto validAngle = [](float a_value) {
			return std::isfinite(a_value) && a_value >= -180.0F && a_value <= 180.0F;
		};
		return std::isfinite(a_settings.zoomStep) && a_settings.zoomStep > 0.0F &&
			std::isfinite(a_settings.minZoomRatio) && a_settings.minZoomRatio > 0.0F &&
			std::isfinite(a_settings.maxZoomRatio) && a_settings.maxZoomRatio >= a_settings.minZoomRatio &&
			std::isfinite(a_settings.offsetX) && std::isfinite(a_settings.offsetY) &&
			std::isfinite(a_settings.offsetZ) && validAngle(a_settings.yaw) &&
			validAngle(a_settings.pitch) && validAngle(a_settings.roll) &&
			std::all_of(a_settings.weaponRules.begin(), a_settings.weaponRules.end(), [](const auto& rule) {
				return (rule.weapon.plugin.empty() || ValidProfileForm(rule.weapon)) &&
					std::all_of(rule.attachments.begin(), rule.attachments.end(), ValidProfileForm);
			});
	}

	inline bool CalculateZoomBounds(float a_original, const Settings& a_settings, float& a_minimum, float& a_maximum)
	{
		if (!std::isfinite(a_original) || a_original <= 0.0F || !ValidSettings(a_settings)) {
			return false;
		}
		const float minimum = a_settings.absoluteZoomLimits ?
			a_settings.minZoomRatio : a_original * a_settings.minZoomRatio;
		const float maximum = a_settings.absoluteZoomLimits ?
			a_settings.maxZoomRatio : a_original * a_settings.maxZoomRatio;
		if (!std::isfinite(minimum) || minimum <= 0.0F || !std::isfinite(maximum)) {
			return false;
		}
		a_minimum = minimum;
		a_maximum = maximum;
		return true;
	}

	inline bool SameProfileName(const std::string& a_left, const std::string& a_right)
	{
		const auto lower = [](char c) {
			return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
		};
		return a_left.size() == a_right.size() &&
			std::equal(a_left.begin(), a_left.end(), a_right.begin(),
				[&](char a, char b) { return lower(a) == lower(b); });
	}

	inline std::string ProfileDisplayName(const std::string& a_name)
	{
		return a_name;
	}

	// Profile names become file names, so they are limited to plain ASCII characters.
	inline bool ValidProfileName(const std::string& a_name)
	{
		if (a_name.empty() || a_name.size() > 64 || a_name.front() == ' ' || a_name.back() == ' ' ||
			a_name.back() == '.') {
			return false;
		}
		// Names become JSON filenames, so path separators, Windows-reserved
		// characters and control characters stay rejected; common punctuation
		// is allowed.
		static const std::string kAllowedPunctuation = " -_()[]{}.,!#%&'+,;=@^~$";
		for (const char c : a_name) {
			const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
				(c >= '0' && c <= '9') ||
				kAllowedPunctuation.find(c) != std::string::npos;
			if (!allowed) {
				return false;
			}
		}
		return true;
	}

	inline std::string NextProfileName(const std::vector<std::string>& a_profiles)
	{
		for (std::size_t number = 1;; ++number) {
			const auto name = "Profile " + std::to_string(number);
			if (std::none_of(a_profiles.begin(), a_profiles.end(),
					[&](const auto& profile) { return SameProfileName(profile, name); })) {
				return name;
			}
		}
	}

	// Derives a new profile name from an existing one: strips any trailing
	// " (N)" suffix to get the base name, then appends the first free
	// " (N)" ("Default" -> "Default (2)", "Default (2)" -> "Default (3)").
	// Falls back to NextProfileName when the base is empty.
	inline std::string NextProfileNameFor(const std::string& a_base, const std::vector<std::string>& a_profiles)
	{
		if (a_base.empty()) {
			return NextProfileName(a_profiles);
		}
		std::string base = a_base;
		const auto open = base.rfind(" (");
		if (open != std::string::npos && open + 3 < base.size() && base.back() == ')' &&
			std::all_of(base.begin() + open + 3, base.end() - 1, [](char c) {
				return c >= '0' && c <= '9';
			})) {
			base = base.substr(0, open);
		}
		for (std::size_t number = 2;; ++number) {
			const auto name = base + " (" + std::to_string(number) + ")";
			if (std::none_of(a_profiles.begin(), a_profiles.end(),
					[&](const auto& profile) { return SameProfileName(profile, name); })) {
				return name;
			}
		}
	}

	const Settings& GetSettings();
	const std::string& GetActiveProfile();
	void LoadSettings();
	bool ProfileCacheReady();
	std::vector<std::string> ListProfiles();
	bool LoadProfile(const std::string& a_name, Settings& a_settings);
	bool SaveProfile(const std::string& a_name, const Settings& a_settings);
	bool CreateProfile(const std::string& a_name, const Settings& a_settings);
	bool DeleteProfile(const std::string& a_name);
	bool ActivateProfile(const std::string& a_name, const Settings& a_settings);
	void SetSettings(const Settings& a_settings);
	bool DebugLoggingEnabled();
	bool SetDebugLogging(bool a_enabled);
	// Skeleton bone name used for the aim-pose rotation helper; from the global config.
	std::string GetRotationBone();
	bool SetRotationBone(const std::string& a_bone);
#ifdef SCROLL_ZOOM_SETTINGS_TEST
	void SetTestSettingsDirectory(const std::string& a_directory);
#endif
}
