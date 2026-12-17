#include "SettingsIO.h"

#include "Settings.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <iomanip>
#include <istream>
#include <iterator>
#include <limits>
#include <ostream>
#include <utility>

namespace ReFinedZoom
{
	namespace
	{
		constexpr const char* kSettingsKeys[] = {
			"zoomStep", "minZoomRatio", "maxZoomRatio", "offsetX", "offsetY", "offsetZ", "yaw", "pitch", "roll"
		};

		bool ReadRuleString(std::istream& a_input, std::string& a_value)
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

		bool ReadProfileForm(std::istream& a_input, ProfileForm& a_form)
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
					// An empty plugin represents "no weapon" and is allowed.
					return a_form.plugin.empty() ? a_form.localId == 0 : (idSeen && ValidProfileForm(a_form));
				}
				if (separator != ',') {
					return false;
				}
			}
		}

		bool ReadWeaponRules(std::istream& a_input, std::vector<ProfileWeaponRule>& a_rules)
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
				bool keywordsSeen = false;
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
					} else if (key == "keywords" && !keywordsSeen) {
						keywordsSeen = true;
						if ((a_input >> std::ws).get() != '[') {
							return false;
						}
						while ((a_input >> std::ws).peek() != ']') {
							if (!rule.keywords.empty() && a_input.get() != ',') {
								return false;
							}
							std::string keyword;
							if (!ReadRuleString(a_input, keyword) || keyword.empty()) {
								return false;
							}
							rule.keywords.push_back(std::move(keyword));
						}
						a_input.get();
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
				// The weapon may be omitted entirely; an omitted weapon matches any weapon.
				if (!weaponSeen || !attachmentsSeen || !keywordsSeen) {
					return false;
				}
				a_rules.push_back(std::move(rule));
			}
			a_input.get();
			return true;
		}
	}

	bool ReadSettings(std::istream& a_input, Settings& a_settings)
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
		bool seenAbsoluteOffset = false;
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
				} else if (key == "absoluteOffset" && !seenAbsoluteOffset) {
					seenAbsoluteOffset = true;
					if (!(a_input >> std::boolalpha >> loaded.absoluteOffset)) {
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
			!seenAbsoluteOffset ||
			a_input.peek() != std::char_traits<char>::eof() || !ValidSettings(loaded)) {
			return false;
		}
		a_settings = loaded;
		return true;
	}

	void WriteSettings(std::ostream& a_output, const Settings& a_settings)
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
		a_output << "  \"absoluteOffset\": " << (a_settings.absoluteOffset ? "true" : "false") << ",\n";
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
			a_output << "], \"keywords\": [";
			for (std::size_t j = 0; j < rule.keywords.size(); ++j) {
				if (j) {
					a_output << ", ";
				}
				a_output << "\"" << rule.keywords[j] << "\"";
			}
			a_output << "]}";
		}
		a_output << "]\n";
		a_output << "}\n";
	}

	bool ReadGlobalConfig(std::istream& a_input, GlobalConfig& a_config)
	{
		a_config = GlobalConfig{};
		bool debugSeen = false;
		bool boneSeen = false;
		bool valid = (a_input >> std::ws).get() == '{';
		while (valid) {
			std::string key;
			if (!ReadRuleString(a_input, key) || (a_input >> std::ws).get() != ':') {
				valid = false;
				break;
			}
			if (key == "debugLogging" && !debugSeen) {
				debugSeen = true;
				valid = static_cast<bool>(a_input >> std::boolalpha >> a_config.debugLogging);
			} else if (key == "rotationBone" && !boneSeen) {
				// Mandatory; the value must be non-empty.
				boneSeen = true;
				valid = ReadRuleString(a_input, a_config.rotationBone) && !a_config.rotationBone.empty();
			} else {
				valid = false;
			}
			if (!valid) {
				break;
			}
			const int separator = (a_input >> std::ws).get();
			if (separator == '}') {
				break;
			}
			valid = separator == ',';
		}
		return valid && debugSeen && boneSeen &&
			(a_input >> std::ws).peek() == std::char_traits<char>::eof();
	}

	void WriteGlobalConfig(std::ostream& a_output, const GlobalConfig& a_config)
	{
		a_output << "{\n  \"debugLogging\": " << (a_config.debugLogging ? "true" : "false")
				 << ",\n  \"rotationBone\": \"" << a_config.rotationBone << "\"\n}\n";
	}
}
