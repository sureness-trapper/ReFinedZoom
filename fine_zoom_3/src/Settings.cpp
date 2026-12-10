#include "Settings.h"

#include <filesystem>
#include <fstream>
#include <string>

#include <Windows.h>

namespace FineZoom3
{
	namespace
	{
		Settings g_settings;

		std::filesystem::path SettingsPath()
		{
			HMODULE module = nullptr;
			if (!::GetModuleHandleExW(
					GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					reinterpret_cast<LPCWSTR>(&SettingsPath),
					&module)) {
				logger::error("Cannot locate the plugin DLL: Windows error {}", ::GetLastError());
				return {};
			}
			std::wstring dll(MAX_PATH, L'\0');
			for (;;) {
				const auto length = ::GetModuleFileNameW(module, dll.data(), static_cast<DWORD>(dll.size()));
				if (length == 0) {
					logger::error("Cannot read the plugin DLL path: Windows error {}", ::GetLastError());
					return {};
				}
				if (length < dll.size()) {
					dll.resize(length);
					break;
				}
				dll.resize(dll.size() * 2);
			}
			return std::filesystem::path(dll).parent_path() / L"scroll_zoom_refined" / L"master_settings.json";
		}
	}

	const Settings& GetSettings()
	{
		return g_settings;
	}

	void LoadSettings()
	{
		const auto path = SettingsPath();
		if (path.empty()) {
			return;
		}
		std::error_code error;
		const bool exists = std::filesystem::exists(path, error);
		if (error) {
			logger::error("Cannot check settings file '{}': {}", path.string(), error.message());
			return;
		}
		if (!exists) {
			logger::info("No settings file found; using defaults");
			return;
		}
		std::ifstream input(path);
		Settings loaded;
		if (!ReadSettings(input, loaded)) {
			logger::error("Invalid or unreadable settings file '{}'; using defaults", path.string());
			return;
		}
		g_settings = loaded;
		logger::info("Loaded settings from '{}'", path.string());
	}

	bool SaveSettings(const Settings& a_settings)
	{
		if (!ValidSettings(a_settings)) {
			logger::error("Refusing to save invalid settings");
			return false;
		}
		const auto path = SettingsPath();
		if (path.empty()) {
			return false;
		}
		std::error_code directoryError;
		std::filesystem::create_directories(path.parent_path(), directoryError);
		if (directoryError) {
			logger::error("Cannot create settings folder '{}': {}", path.parent_path().string(), directoryError.message());
			return false;
		}
		auto temp = path;
		temp += L".tmp";
		std::ofstream output(temp, std::ios::trunc);
		WriteSettings(output, a_settings);
		output.close();
		if (!output) {
			logger::error("Cannot write settings file '{}'", temp.string());
			return false;
		}
		if (!::MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
			logger::error("Cannot replace settings file '{}': Windows error {}", path.string(), ::GetLastError());
			return false;
		}
		return true;
	}

	void SetSettings(const Settings& a_settings)
	{
		g_settings = a_settings;
	}
}
