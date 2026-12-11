#include "Settings.h"
#include "ProfileRules.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include <Windows.h>

namespace FineZoom3
{
	namespace
	{
		Settings g_settings;
		std::string g_activeProfile;
#ifdef SCROLL_ZOOM_SETTINGS_TEST
		std::filesystem::path g_testSettingsDirectory;
#endif

		std::filesystem::path PluginDataDirectory()
		{
#ifdef SCROLL_ZOOM_SETTINGS_TEST
			if (!g_testSettingsDirectory.empty()) {
				return g_testSettingsDirectory;
			}
#endif
			HMODULE module = nullptr;
			if (!::GetModuleHandleExW(
					GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					reinterpret_cast<LPCWSTR>(&PluginDataDirectory),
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
			return std::filesystem::path(dll).parent_path() / L"scroll_zoom_refined";
		}

		std::filesystem::path ProfilesDirectory()
		{
			const auto directory = PluginDataDirectory();
			return directory.empty() ? directory : directory / L"profiles";
		}

		std::filesystem::path ProfilePath(const std::string& a_name)
		{
			const auto directory = ProfilesDirectory();
			if (directory.empty() || !ValidProfileName(a_name)) {
				return {};
			}
			return directory / (std::filesystem::path(a_name).wstring() + L".json");
		}

		template <class Writer>
		bool WriteFile(const std::filesystem::path& a_path, Writer a_write, bool a_replace = true)
		{
			if (a_path.empty()) {
				return false;
			}
			std::error_code directoryError;
			std::filesystem::create_directories(a_path.parent_path(), directoryError);
			if (directoryError) {
				logger::error("Cannot create settings folder '{}': {}", a_path.parent_path().string(), directoryError.message());
				return false;
			}
			auto temp = a_path;
			temp += L".tmp";
			std::ofstream output(temp, std::ios::trunc);
			a_write(output);
			output.close();
			if (!output) {
				logger::error("Cannot write settings file '{}'", temp.string());
				return false;
			}
			const DWORD flags = MOVEFILE_WRITE_THROUGH | (a_replace ? MOVEFILE_REPLACE_EXISTING : 0);
			if (!::MoveFileExW(temp.c_str(), a_path.c_str(), flags)) {
				logger::error("Cannot save settings file '{}': Windows error {}", a_path.string(), ::GetLastError());
				return false;
			}
			return true;
		}

		bool WriteSettingsFile(const std::filesystem::path& a_path, const Settings& a_settings, bool a_replace = true)
		{
			if (!ValidSettings(a_settings)) {
				logger::error("Refusing to save invalid settings");
				return false;
			}
			return WriteFile(a_path, [&](std::ostream& output) { WriteSettings(output, a_settings); }, a_replace);
		}

		std::filesystem::path ActiveProfilePath()
		{
			const auto directory = PluginDataDirectory();
			return directory.empty() ? directory : directory / L"active_profile.txt";
		}
	}

	const Settings& GetSettings()
	{
		return g_settings;
	}

	const std::string& GetActiveProfile()
	{
		return g_activeProfile;
	}

	void LoadSettings()
	{
		g_settings = Settings{};
		g_activeProfile.clear();
		const auto activePath = ActiveProfilePath();
		std::error_code error;
		const bool exists = !activePath.empty() && std::filesystem::exists(activePath, error);
		if (error) {
			logger::error("Cannot check active profile file '{}': {}", activePath.string(), error.message());
		} else if (exists) {
			std::ifstream input(activePath);
			std::string name;
			std::getline(input, name);
			if (input && (name.empty() || ValidProfileName(name)) &&
				(input >> std::ws).peek() == std::char_traits<char>::eof()) {
				g_activeProfile = name;
			} else {
				logger::error("Invalid or unreadable active profile file '{}'; selecting an available profile", activePath.string());
			}
		}

		Settings loaded;
		if (!g_activeProfile.empty()) {
			if (LoadProfile(g_activeProfile, loaded)) {
				g_settings = loaded;
				logger::info("Loaded profile '{}'", g_activeProfile);
				return;
			}
			logger::warn("Cannot load active profile '{}'; selecting an available profile", g_activeProfile);
			g_activeProfile.clear();
		}
		std::vector<ProfileCandidate> candidates;
		for (const auto& name : ListProfiles()) {
			if (!LoadProfile(name, loaded)) {
				logger::error("Cannot select a profile because '{}' is unreadable; using unsaved defaults", name);
				return;
			}
			candidates.push_back({ name, { loaded.layer, loaded.priority, {} } });
		}
		const auto winners = WinningProfileLayers(candidates, {});
		if (!winners.empty() && LoadProfile(winners.front().name, loaded)) {
			g_activeProfile = winners.front().name;
			g_settings = loaded;
			logger::info("Loaded profile '{}'", g_activeProfile);
		}
	}

	std::vector<std::string> ListProfiles()
	{
		std::vector<std::string> names;
		const auto directory = ProfilesDirectory();
		if (directory.empty()) {
			return names;
		}
		std::error_code error;
		std::filesystem::directory_iterator iterator(directory, error);
		if (error) {
			if (error != std::errc::no_such_file_or_directory) {
				logger::error("Cannot list profiles in '{}': {}", directory.string(), error.message());
			}
			return names;
		}
		for (const auto end = std::filesystem::directory_iterator(); iterator != end; iterator.increment(error)) {
			if (error) {
				break;
			}
			const auto& path = iterator->path();
			if (path.extension() != L".json") {
				continue;
			}
			const auto stem = path.stem().wstring();
			std::string name;
			bool ascii = true;
			for (const wchar_t c : stem) {
				ascii = ascii && c < 128;
				name.push_back(static_cast<char>(c));
			}
			if (ascii && ValidProfileName(name)) {
				names.push_back(std::move(name));
			}
		}
		if (error) {
			logger::error("Cannot finish listing profiles in '{}': {}", directory.string(), error.message());
		}
		std::sort(names.begin(), names.end());
		return names;
	}

	bool LoadProfile(const std::string& a_name, Settings& a_settings)
	{
		const auto path = ProfilePath(a_name);
		if (path.empty()) {
			return false;
		}
		std::ifstream input(path);
		if (!ReadSettings(input, a_settings)) {
			logger::error("Invalid or unreadable profile '{}'", path.string());
			return false;
		}
		return true;
	}

	bool SaveProfile(const std::string& a_name, const Settings& a_settings)
	{
		return WriteSettingsFile(ProfilePath(a_name), a_settings);
	}

	bool CreateProfile(const std::string& a_name, const Settings& a_settings)
	{
		return WriteSettingsFile(ProfilePath(a_name), a_settings, false);
	}

	bool DeleteProfile(const std::string& a_name)
	{
		const auto path = ProfilePath(a_name);
		std::error_code error;
		const bool removed = !path.empty() && std::filesystem::remove(path, error);
		if (!removed || error) {
			logger::error("Cannot delete profile '{}': {}", a_name, error ? error.message() : "file not found");
			return false;
		}
		return true;
	}

	bool ActivateProfile(const std::string& a_name, const Settings& a_settings)
	{
		if ((!a_name.empty() && !ValidProfileName(a_name)) || !ValidSettings(a_settings)) {
			logger::error("Cannot activate invalid profile '{}'", a_name);
			return false;
		}
		if (!WriteFile(ActiveProfilePath(), [&](std::ostream& output) { output << a_name << '\n'; })) {
			return false;
		}
		g_activeProfile = a_name;
		g_settings = a_settings;
		return true;
	}

	void SetSettings(const Settings& a_settings)
	{
		g_settings = a_settings;
	}

#ifdef SCROLL_ZOOM_SETTINGS_TEST
	void SetTestSettingsDirectory(const std::string& a_directory)
	{
		g_testSettingsDirectory = a_directory;
	}
#endif
}
