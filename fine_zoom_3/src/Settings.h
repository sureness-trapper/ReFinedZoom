#pragma once

#include <cmath>
#include <iomanip>
#include <istream>
#include <iterator>
#include <limits>
#include <ostream>
#include <string>

namespace FineZoom3
{
	struct Settings
	{
		float zoomStep{ 0.5F };
		float minZoomRatio{ 1.0F };
		float maxZoomRatio{ 4.0F };
		float offsetX{ 0.0F };
		float offsetY{ 0.0F };
		float offsetZ{ 0.0F };
		float yaw{ 0.0F };
		float pitch{ 0.0F };
		float roll{ 0.0F };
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
		const float minimum = a_original * a_settings.minZoomRatio;
		const float maximum = a_original * a_settings.maxZoomRatio;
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

	inline bool ReadSettings(std::istream& a_input, Settings& a_settings)
	{
		Settings loaded;
		float* const fields[] = {
			&loaded.zoomStep, &loaded.minZoomRatio, &loaded.maxZoomRatio,
			&loaded.offsetX, &loaded.offsetY, &loaded.offsetZ,
			&loaded.yaw, &loaded.pitch, &loaded.roll
		};
		bool seen[std::size(fields)]{};
		const auto skipSpace = [&]() { a_input >> std::ws; };

		skipSpace();
		if (a_input.get() != '{') {
			return false;
		}
		for (std::size_t count = 0; count < std::size(fields); ++count) {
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
			if (index == std::size(kSettingsKeys) || seen[index] || !(a_input >> *fields[index])) {
				return false;
			}
			seen[index] = true;
			skipSpace();
			const int separator = a_input.get();
			if (separator != (count + 1 < std::size(fields) ? ',' : '}')) {
				return false;
			}
		}
		skipSpace();
		if (a_input.peek() != std::char_traits<char>::eof() || !ValidSettings(loaded)) {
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
					 << (index + 1 < std::size(values) ? ",\n" : "\n");
		}
		a_output << "}\n";
	}

	const Settings& GetSettings();
	void LoadSettings();
	bool SaveSettings(const Settings& a_settings);
	void SetSettings(const Settings& a_settings);
}
