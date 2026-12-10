#include "Settings.h"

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
		std::string g_activeProfile = kMasterProfile;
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

		std::filesystem::path SettingsPath()
		{
			const auto directory = PluginDataDirectory();
			return directory.empty() ? directory : directory / L"master_settings.json";
		}

		std::filesystem::path ProfilesDirectory()
		{
			const auto directory = PluginDataDirectory();
			return directory.empty() ? directory : directory / L"profiles";
		}

		std::filesystem::path ProfilePath(const std::string& a_name)
		{
			if (SameProfileName(a_name, kMasterProfile)) {
				return SettingsPath();
			}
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
		g_activeProfile = kMasterProfile;
		const auto activePath = ActiveProfilePath();
		std::error_code error;
		const bool exists = !activePath.empty() && std::filesystem::exists(activePath, error);
		if (error) {
			logger::error("Cannot check active profile file '{}': {}", activePath.string(), error.message());
		} else if (exists) {
			std::ifstream input(activePath);
			std::string name;
			std::getline(input, name);
			if (input && ValidProfileName(name) && (input >> std::ws).peek() == std::char_traits<char>::eof()) {
				g_activeProfile = SameProfileName(name, kMasterProfile) ? kMasterProfile : name;
			} else {
				logger::error("Invalid or unreadable active profile file '{}'; using master settings", activePath.string());
			}
		}

		Settings loaded;
		if (!LoadProfile(g_activeProfile, loaded)) {
			logger::error("Cannot load active profile '{}'; trying master settings", g_activeProfile);
			g_activeProfile = kMasterProfile;
			if (!LoadProfile(g_activeProfile, loaded)) {
				logger::error("Cannot load master settings; using defaults");
				return;
			}
		}
		g_settings = loaded;
		logger::info("Loaded profile '{}'", g_activeProfile);
	}

	std::vector<std::string> ListProfiles()
	{
		std::vector<std::string> names{ kMasterProfile };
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
			if (ascii && ValidProfileName(name) && !SameProfileName(name, kMasterProfile)) {
				names.push_back(std::move(name));
			}
		}
		if (error) {
			logger::error("Cannot finish listing profiles in '{}': {}", directory.string(), error.message());
		}
		std::sort(names.begin() + 1, names.end());
		return names;
	}

	bool LoadProfile(const std::string& a_name, Settings& a_settings)
	{
		const auto path = ProfilePath(a_name);
		if (path.empty()) {
			return false;
		}
		if (SameProfileName(a_name, kMasterProfile)) {
			std::error_code error;
			const bool exists = std::filesystem::exists(path, error);
			if (error) {
				logger::error("Cannot check master settings '{}': {}", path.string(), error.message());
				return false;
			}
			if (!exists) {
				a_settings = Settings{};
				return true;
			}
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
		if (SameProfileName(a_name, kMasterProfile) || SameProfileName(a_name, kDefaultProfileLabel)) {
			logger::error("Cannot create a profile with a reserved name '{}'", a_name);
			return false;
		}
		return WriteSettingsFile(ProfilePath(a_name), a_settings, false);
	}

	bool DeleteProfile(const std::string& a_name)
	{
		if (SameProfileName(a_name, kMasterProfile)) {
			logger::error("Cannot delete the master settings profile");
			return false;
		}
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
		if (!ValidProfileName(a_name) || !ValidSettings(a_settings)) {
			logger::error("Cannot activate invalid profile '{}'", a_name);
			return false;
		}
		const auto name = SameProfileName(a_name, kMasterProfile) ? std::string{ kMasterProfile } : a_name;
		if (!WriteFile(ActiveProfilePath(), [&](std::ostream& output) { output << name << '\n'; })) {
			return false;
		}
		g_activeProfile = name;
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
