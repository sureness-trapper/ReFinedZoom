#pragma once

#include <iosfwd>

namespace ReFinedZoom
{
	struct Settings;

	bool ReadSettings(std::istream& a_input, Settings& a_settings);
	void WriteSettings(std::ostream& a_output, const Settings& a_settings);
	bool ReadDebugLogging(std::istream& a_input, bool& a_debug);
	void WriteDebugLogging(std::ostream& a_output, bool a_debug);
}
