#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <iomanip>
#include <istream>
#include <iterator>
#include <limits>
#include <ostream>
#include <string>
#include <vector>

namespace FineZoom3
{
	struct ProfileForm
	{
		std::string plugin;
		std::uint32_t localId{ 0 };
	};

	struct ProfileWeaponRule
	{
		ProfileForm weapon;
		std::vector<ProfileForm> attachments;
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
		bool seeThroughScopes{ true };
		bool rememberZoomLevel{ false };
		bool powerArmorOnly{ false };
		int layer{ 0 };
		int priority{ 0 };
		std::vector<ProfileWeaponRule> weaponRules;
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
				return ValidProfileForm(rule.weapon) &&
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

	inline bool ReadRuleString(std::istream& a_input, std::string& a_value)
	{
		a_input >> std::ws;
		if (a_input.get() != '"') {
			return false;
		}
		a_value.clear();
		for (int c = a_input.get(); c != '"'; c = a_input.get()) {
			if (c == std::char_traits<char>::eof() || c < 32 || c == '\\' || a_value.size() >= 255) {
				return false;
			}
			a_value.push_back(static_cast<char>(c));
		}
		return true;
	}

	inline bool ReadProfileForm(std::istream& a_input, ProfileForm& a_form)
	{
		a_input >> std::ws;
		if (a_input.get() != '{') {
			return false;
		}
		bool pluginSeen = false;
		bool idSeen = false;
		for (;;) {
			std::string key;
			if (!ReadRuleString(a_input, key) || (a_input >> std::ws).get() != ':') {
				return false;
			}
			if (key == "plugin" && !pluginSeen) {
				pluginSeen = true;
				if (!ReadRuleString(a_input, a_form.plugin)) {
					return false;
				}
			} else if (key == "localId" && !idSeen) {
				idSeen = true;
				std::string id;
				if (!ReadRuleString(a_input, id) || id.size() < 3 || id[0] != '0' ||
					(id[1] != 'x' && id[1] != 'X')) {
					return false;
				}
				const auto result = std::from_chars(id.data() + 2, id.data() + id.size(), a_form.localId, 16);
				if (result.ec != std::errc{} || result.ptr != id.data() + id.size()) {
					return false;
				}
			} else {
				return false;
			}
			const int separator = (a_input >> std::ws).get();
			if (separator == '}') {
				return pluginSeen && idSeen && ValidProfileForm(a_form);
			}
			if (separator != ',') {
				return false;
			}
		}
	}

	inline bool ReadWeaponRules(std::istream& a_input, std::vector<ProfileWeaponRule>& a_rules)
	{
		a_input >> std::ws;
		if (a_input.get() != '[') {
			return false;
		}
		while ((a_input >> std::ws).peek() != ']') {
			if (!a_rules.empty() && a_input.get() != ',') {
				return false;
			}
			if ((a_input >> std::ws).get() != '{') {
				return false;
			}
			ProfileWeaponRule rule;
			bool weaponSeen = false;
			bool attachmentsSeen = false;
			for (;;) {
				std::string key;
				if (!ReadRuleString(a_input, key) || (a_input >> std::ws).get() != ':') {
					return false;
				}
				if (key == "weapon" && !weaponSeen) {
					weaponSeen = true;
					if (!ReadProfileForm(a_input, rule.weapon)) {
						return false;
					}
				} else if (key == "attachments" && !attachmentsSeen) {
					attachmentsSeen = true;
					if ((a_input >> std::ws).get() != '[') {
						return false;
					}
					while ((a_input >> std::ws).peek() != ']') {
						if (!rule.attachments.empty() && a_input.get() != ',') {
							return false;
						}
						ProfileForm attachment;
						if (!ReadProfileForm(a_input, attachment)) {
							return false;
						}
						rule.attachments.push_back(std::move(attachment));
					}
					a_input.get();
				} else {
					return false;
				}
				const int separator = (a_input >> std::ws).get();
				if (separator == '}') {
					break;
				}
				if (separator != ',') {
					return false;
				}
			}
			if (!weaponSeen || !attachmentsSeen) {
				return false;
			}
			a_rules.push_back(std::move(rule));
		}
		a_input.get();
		return true;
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
		bool seenRememberZoomLevel = false;
		bool seenPowerArmorOnly = false;
		bool seenLayer = false;
		bool seenPriority = false;
		bool seenWeaponRules = false;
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
				} else if (key == "rememberZoomLevel" && !seenRememberZoomLevel) {
					seenRememberZoomLevel = true;
					if (!(a_input >> std::boolalpha >> loaded.rememberZoomLevel)) {
						return false;
					}
				} else if (key == "powerArmorOnly" && !seenPowerArmorOnly) {
					seenPowerArmorOnly = true;
					if (!(a_input >> std::boolalpha >> loaded.powerArmorOnly)) {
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
				} else if (key == "weaponRules" && !seenWeaponRules) {
					seenWeaponRules = true;
					if (!ReadWeaponRules(a_input, loaded.weaponRules)) {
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
		a_output << "  \"rememberZoomLevel\": " << (a_settings.rememberZoomLevel ? "true" : "false") << ",\n";
		a_output << "  \"powerArmorOnly\": " << (a_settings.powerArmorOnly ? "true" : "false") << ",\n";
		a_output << "  \"layer\": " << a_settings.layer << ",\n";
		a_output << "  \"priority\": " << a_settings.priority << ",\n";
		a_output << "  \"weaponRules\": [";
		for (std::size_t i = 0; i < a_settings.weaponRules.size(); ++i) {
			const auto& rule = a_settings.weaponRules[i];
			const auto writeForm = [&](const ProfileForm& form) {
				a_output << "{\"plugin\": \"" << form.plugin << "\", \"localId\": \""
						 << std::format("0x{:06X}", form.localId) << "\"}";
			};
			a_output << (i ? ", " : "") << "{\"weapon\": ";
			writeForm(rule.weapon);
			a_output << ", \"attachments\": [";
			for (std::size_t j = 0; j < rule.attachments.size(); ++j) {
				if (j) {
					a_output << ", ";
				}
				writeForm(rule.attachments[j]);
			}
			a_output << "]}";
		}
		a_output << "]\n";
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
#ifdef SCROLL_ZOOM_SETTINGS_TEST
	void SetTestSettingsDirectory(const std::string& a_directory);
#endif
}
