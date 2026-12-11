#pragma once

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <istream>
#include <iterator>
#include <limits>
#include <ostream>
#include <string>
#include <vector>

namespace FineZoom3
{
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
		bool seeThroughScopes{ true };
		int layer{ 0 };
		int priority{ 0 };
	};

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
			validAngle(a_settings.pitch) && validAngle(a_settings.roll);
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

	inline constexpr const char* kSettingsKeys[] = {
		"zoomStep", "minZoomRatio", "maxZoomRatio", "offsetX", "offsetY", "offsetZ", "yaw", "pitch", "roll"
	};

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

	inline bool ReadSettings(std::istream& a_input, Settings& a_settings)
	{
		Settings loaded;
		float* const fields[] = {
			&loaded.zoomStep, &loaded.minZoomRatio, &loaded.maxZoomRatio,
			&loaded.offsetX, &loaded.offsetY, &loaded.offsetZ,
			&loaded.yaw, &loaded.pitch, &loaded.roll
		};
		bool seen[std::size(fields)]{};
		bool seenStaticOptics = false;
		bool seenAbsoluteZoomLimits = false;
		bool seenSeeThroughScopes = false;
		bool seenLayer = false;
		bool seenPriority = false;
		const auto skipSpace = [&]() { a_input >> std::ws; };

		skipSpace();
		if (a_input.get() != '{') {
			return false;
		}
		for (;;) {
			skipSpace();
			if (a_input.get() != '"') {
				return false;
			}
			std::string key;
			if (!std::getline(a_input, key, '"')) {
				return false;
			}
			skipSpace();
			if (a_input.get() != ':') {
				return false;
			}
			std::size_t index = 0;
			while (index < std::size(kSettingsKeys) && key != kSettingsKeys[index]) {
				++index;
			}
			if (index == std::size(kSettingsKeys)) {
				if (key == "staticOptics" && !seenStaticOptics) {
					seenStaticOptics = true;
					if (!(a_input >> std::boolalpha >> loaded.staticOptics)) {
						return false;
					}
				} else if (key == "absoluteZoomLimits" && !seenAbsoluteZoomLimits) {
					seenAbsoluteZoomLimits = true;
					if (!(a_input >> std::boolalpha >> loaded.absoluteZoomLimits)) {
						return false;
					}
				} else if (key == "seeThroughScopes" && !seenSeeThroughScopes) {
					seenSeeThroughScopes = true;
					if (!(a_input >> std::boolalpha >> loaded.seeThroughScopes)) {
						return false;
					}
				} else if (key == "layer" && !seenLayer) {
					seenLayer = true;
					if (!(a_input >> loaded.layer)) {
						return false;
					}
				} else if (key == "priority" && !seenPriority) {
					seenPriority = true;
					if (!(a_input >> loaded.priority)) {
						return false;
					}
				} else {
					return false;
				}
			} else {
				if (seen[index] || !(a_input >> *fields[index])) {
					return false;
				}
				seen[index] = true;
			}
			skipSpace();
			const int separator = a_input.get();
			if (separator == '}') {
				break;
			}
			if (separator != ',') {
				return false;
			}
		}
		skipSpace();
		if (!std::all_of(std::begin(seen), std::end(seen), [](bool a_seen) { return a_seen; }) ||
			a_input.peek() != std::char_traits<char>::eof() || !ValidSettings(loaded)) {
			return false;
		}
		a_settings = loaded;
		return true;
	}

	inline void WriteSettings(std::ostream& a_output, const Settings& a_settings)
	{
		const float values[] = {
			a_settings.zoomStep, a_settings.minZoomRatio, a_settings.maxZoomRatio,
			a_settings.offsetX, a_settings.offsetY, a_settings.offsetZ,
			a_settings.yaw, a_settings.pitch, a_settings.roll
		};
		a_output << std::setprecision(std::numeric_limits<float>::max_digits10) << "{\n";
		for (std::size_t index = 0; index < std::size(values); ++index) {
			a_output << "  \"" << kSettingsKeys[index] << "\": " << values[index]
					 << ",\n";
		}
		a_output << "  \"staticOptics\": " << (a_settings.staticOptics ? "true" : "false") << ",\n";
		a_output << "  \"absoluteZoomLimits\": " << (a_settings.absoluteZoomLimits ? "true" : "false") << ",\n";
		a_output << "  \"seeThroughScopes\": " << (a_settings.seeThroughScopes ? "true" : "false") << ",\n";
		a_output << "  \"layer\": " << a_settings.layer << ",\n";
		a_output << "  \"priority\": " << a_settings.priority << "\n";
		a_output << "}\n";
	}

	// Profile names become file names, so they are limited to plain ASCII characters.
	inline bool ValidProfileName(const std::string& a_name)
	{
		if (a_name.empty() || a_name.size() > 64 || a_name.front() == ' ' || a_name.back() == ' ') {
			return false;
		}
		for (const char c : a_name) {
			const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
				(c >= '0' && c <= '9') || c == ' ' || c == '_' || c == '-';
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

	const Settings& GetSettings();
	const std::string& GetActiveProfile();
	void LoadSettings();
	std::vector<std::string> ListProfiles();
	bool LoadProfile(const std::string& a_name, Settings& a_settings);
	bool SaveProfile(const std::string& a_name, const Settings& a_settings);
	bool CreateProfile(const std::string& a_name, const Settings& a_settings);
	bool DeleteProfile(const std::string& a_name);
	bool ActivateProfile(const std::string& a_name, const Settings& a_settings);
	void SetSettings(const Settings& a_settings);
#ifdef SCROLL_ZOOM_SETTINGS_TEST
	void SetTestSettingsDirectory(const std::string& a_directory);
#endif
}
