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
		struct CachedProfile
		{
			std::string name;
			Settings settings;
		};
		std::vector<CachedProfile> g_profiles;
		bool g_profileCacheReady{ false };
#ifdef SCROLL_ZOOM_SETTINGS_TEST
		std::filesystem::path g_testSettingsDirectory;
#endif

		bool g_debugLogging{ false };

		std::filesystem::path PluginsDirectory()
		{
#ifdef SCROLL_ZOOM_SETTINGS_TEST
			if (!g_testSettingsDirectory.empty()) {
				return g_testSettingsDirectory;
			}
#endif
			HMODULE module = nullptr;
			if (!::GetModuleHandleExW(
					GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					reinterpret_cast<LPCWSTR>(&PluginsDirectory),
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
			return std::filesystem::path(dll).parent_path();
		}

		std::filesystem::path ProfilesDirectory()
		{
			const auto directory = PluginsDirectory();
			return directory.empty() ? directory : directory / L"scroll_zoom_refined";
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

		std::filesystem::path GlobalSettingsPath()
		{
			const auto directory = PluginsDirectory();
			return directory.empty() ? directory : directory / L"scroll_zoom_refined.json";
		}

		bool WriteGlobalSettings(const std::string& a_profile, bool a_debug)
		{
			return WriteFile(GlobalSettingsPath(), [&](std::ostream& output) {
				output << "{\n  \"activeProfile\": \"" << a_profile << "\",\n"
					   << "  \"debugLogging\": " << (a_debug ? "true" : "false") << "\n}\n";
			});
		}

		bool ReadGlobalSettings(std::string& a_profile, bool& a_debug)
		{
			const auto path = GlobalSettingsPath();
			if (path.empty()) {
				return false;
			}
			std::error_code error;
			const bool exists = std::filesystem::exists(path, error);
			if (error) {
				logger::error("Cannot check global settings '{}': {}", path.string(), error.message());
				return false;
			}
			if (!exists) {
				a_profile.clear();
				a_debug = false;
				return WriteGlobalSettings(a_profile, a_debug);
			}
			std::ifstream input(path);
			bool profileSeen = false;
			bool debugSeen = false;
			bool valid = (input >> std::ws).get() == '{';
			while (valid) {
				std::string key;
				if (!ReadRuleString(input, key) || (input >> std::ws).get() != ':') {
					valid = false;
					break;
				}
				if (key == "activeProfile" && !profileSeen) {
					profileSeen = true;
					valid = ReadRuleString(input, a_profile) && (a_profile.empty() || ValidProfileName(a_profile));
				} else if (key == "debugLogging" && !debugSeen) {
					debugSeen = true;
					valid = static_cast<bool>(input >> std::boolalpha >> a_debug);
				} else {
					valid = false;
				}
				if (!valid) {
					break;
				}
				const int separator = (input >> std::ws).get();
				if (separator == '}') {
					break;
				}
				valid = separator == ',';
			}
			if (!valid || !profileSeen || !debugSeen ||
				(input >> std::ws).peek() != std::char_traits<char>::eof()) {
				logger::error("Invalid or unreadable global settings '{}'; settings were not changed", path.string());
				return false;
			}
			return true;
		}

		bool ReloadProfileCache()
		{
			const auto directory = ProfilesDirectory();
			if (directory.empty()) {
				g_profileCacheReady = false;
				return false;
			}
			std::vector<CachedProfile> profiles;
			std::error_code error;
			std::filesystem::directory_iterator iterator(directory, error);
			if (error && error != std::errc::no_such_file_or_directory) {
				logger::error("Cannot list profiles in '{}': {}", directory.string(), error.message());
				g_profileCacheReady = false;
				return false;
			}
			error.clear();
			for (const auto end = std::filesystem::directory_iterator(); iterator != end;) {
				const auto& path = iterator->path();
				if (path.extension() == L".json") {
					const auto stem = path.stem().wstring();
					std::string name;
					bool ascii = true;
					for (const wchar_t c : stem) {
						ascii = ascii && c < 128;
						name.push_back(static_cast<char>(c));
					}
					if (ascii && ValidProfileName(name)) {
						Settings settings;
						std::ifstream input(path);
						if (!ReadSettings(input, settings)) {
							logger::error("Invalid or unreadable profile '{}'; profile cache was not refreshed", path.string());
							g_profileCacheReady = false;
							return false;
						}
						profiles.push_back({ std::move(name), std::move(settings) });
					}
				}
				iterator.increment(error);
				if (error) {
					break;
				}
			}
			if (error) {
				logger::error("Cannot finish listing profiles in '{}': {}", directory.string(), error.message());
				g_profileCacheReady = false;
				return false;
			}
			std::sort(profiles.begin(), profiles.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
			g_profiles = std::move(profiles);
			g_profileCacheReady = true;
			return true;
		}

		void CacheProfile(const std::string& a_name, const Settings& a_settings)
		{
			const auto found = std::find_if(g_profiles.begin(), g_profiles.end(), [&](const auto& profile) {
				return SameProfileName(profile.name, a_name);
			});
			if (found != g_profiles.end()) {
				found->settings = a_settings;
			} else {
				g_profiles.push_back({ a_name, a_settings });
				std::sort(g_profiles.begin(), g_profiles.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
			}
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
		std::string activeProfile;
		bool debugLogging = false;
		if (!ReadGlobalSettings(activeProfile, debugLogging) || !ReloadProfileCache()) {
			g_profileCacheReady = false;
			logger::error("Keeping current settings because the profile cache could not be refreshed");
			return;
		}
		g_debugLogging = debugLogging;
		spdlog::set_level(g_debugLogging ? spdlog::level::debug : spdlog::level::info);
		g_settings = Settings{};
		g_activeProfile = std::move(activeProfile);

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
			candidates.push_back({ name, { loaded.layer, loaded.priority, loaded.weaponRules, loaded.powerArmorOnly } });
		}
		const auto winners = WinningProfileLayers(candidates, {});
		if (!winners.empty() && LoadProfile(winners.front().name, loaded)) {
			g_activeProfile = winners.front().name;
			g_settings = loaded;
			logger::info("Loaded profile '{}'", g_activeProfile);
		}
	}

	bool ProfileCacheReady()
	{
		return g_profileCacheReady;
	}

	std::vector<std::string> ListProfiles()
	{
		std::vector<std::string> names;
		names.reserve(g_profiles.size());
		for (const auto& profile : g_profiles) {
			names.push_back(profile.name);
		}
		return names;
	}

	bool LoadProfile(const std::string& a_name, Settings& a_settings)
	{
		if (!g_profileCacheReady) {
			logger::error("Cannot load profile '{}': profile cache is unavailable", a_name);
			return false;
		}
		const auto found = std::find_if(g_profiles.begin(), g_profiles.end(), [&](const auto& profile) {
			return SameProfileName(profile.name, a_name);
		});
		if (found == g_profiles.end()) {
			logger::error("Profile '{}' is not in the profile cache", a_name);
			return false;
		}
		a_settings = found->settings;
		return true;
	}

	bool SaveProfile(const std::string& a_name, const Settings& a_settings)
	{
		if (!g_profileCacheReady) {
			logger::error("Cannot save profile '{}': profile cache is unavailable", a_name);
			return false;
		}
		if (!WriteSettingsFile(ProfilePath(a_name), a_settings)) {
			return false;
		}
		CacheProfile(a_name, a_settings);
		return true;
	}

	bool CreateProfile(const std::string& a_name, const Settings& a_settings)
	{
		if (!g_profileCacheReady) {
			logger::error("Cannot create profile '{}': profile cache is unavailable", a_name);
			return false;
		}
		if (!WriteSettingsFile(ProfilePath(a_name), a_settings, false)) {
			return false;
		}
		CacheProfile(a_name, a_settings);
		return true;
	}

	bool DeleteProfile(const std::string& a_name)
	{
		if (!g_profileCacheReady) {
			logger::error("Cannot delete profile '{}': profile cache is unavailable", a_name);
			return false;
		}
		const auto path = ProfilePath(a_name);
		std::error_code error;
		const bool removed = !path.empty() && std::filesystem::remove(path, error);
		if (!removed || error) {
			logger::error("Cannot delete profile '{}': {}", a_name, error ? error.message() : "file not found");
			return false;
		}
		g_profiles.erase(std::remove_if(g_profiles.begin(), g_profiles.end(), [&](const auto& profile) {
			return SameProfileName(profile.name, a_name);
		}), g_profiles.end());
		return true;
	}

	bool ActivateProfile(const std::string& a_name, const Settings& a_settings)
	{
		if ((!a_name.empty() && !ValidProfileName(a_name)) || !ValidSettings(a_settings)) {
			logger::error("Cannot activate invalid profile '{}'", a_name);
			return false;
		}
		if (!g_profileCacheReady) {
			logger::error("Cannot activate profile '{}': profile cache is unavailable", a_name);
			return false;
		}
		if (!WriteGlobalSettings(a_name, g_debugLogging)) {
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
