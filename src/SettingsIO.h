#pragma once

#include <iosfwd>

namespace ReFinedZoom
{
	struct Settings;
	struct GlobalConfig;

	bool ReadSettings(std::istream& a_input, Settings& a_settings);
	void WriteSettings(std::ostream& a_output, const Settings& a_settings);
	bool ReadGlobalConfig(std::istream& a_input, GlobalConfig& a_config);
	void WriteGlobalConfig(std::ostream& a_output, const GlobalConfig& a_config);
}
