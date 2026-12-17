#include "Settings.h"
#include "SettingsIO.h"
#include "ProfileRules.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

#include <Windows.h>

namespace ReFinedZoom
{
	namespace
	{
		struct CachedProfile
		{
			std::string name;
			Settings settings;
		};
		struct ProfileState
		{
			// Profile data is game-thread owned; debug logging can also change on the render thread.
			Settings settings;
			std::string activeProfile;
			std::vector<CachedProfile> profiles;
			bool cacheReady{ false };
			std::atomic<bool> debugLogging{ false };
			// Game-thread owned like the profile settings; debugMutex guards the
			// read/write pair against SetDebugLogging running on the render thread.
			std::string rotationBone{ kDefaultRotationBone };
			std::mutex debugMutex;
		};
		ProfileState g_state;
#ifdef SCROLL_ZOOM_SETTINGS_TEST
		std::filesystem::path g_testSettingsDirectory;
#endif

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
			return directory.empty() ? directory : directory / L"refined_zoom";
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
			return directory.empty() ? directory : directory / L"refined_zoom.json";
		}

		bool WriteGlobalSettings(const GlobalConfig& a_config)
		{
			return WriteFile(GlobalSettingsPath(), [&](std::ostream& output) {
				WriteGlobalConfig(output, a_config);
			});
		}

		bool ReadGlobalSettings(GlobalConfig& a_config)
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
				a_config = GlobalConfig{};
				return WriteGlobalSettings(a_config);
			}
			std::ifstream input(path);
			if (!ReadGlobalConfig(input, a_config)) {
				logger::error("Invalid or unreadable global settings '{}'; settings were not changed", path.string());
				return false;
			}
			return true;
		}

		bool ReloadProfileCache()
		{
			const auto directory = ProfilesDirectory();
			if (directory.empty()) {
				g_state.cacheReady = false;
				return false;
			}
			std::vector<CachedProfile> profiles;
			std::error_code error;
			std::filesystem::directory_iterator iterator(directory, error);
			if (error && error != std::errc::no_such_file_or_directory) {
				logger::error("Cannot list profiles in '{}': {}", directory.string(), error.message());
				g_state.cacheReady = false;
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
								logger::error("Invalid or unreadable profile '{}'; skipping", path.string());
							} else {
								profiles.push_back({ std::move(name), std::move(settings) });
						}
					}
				}
				iterator.increment(error);
				if (error) {
					break;
				}
			}
			if (error) {
				logger::error("Cannot finish listing profiles in '{}': {}", directory.string(), error.message());
				g_state.cacheReady = false;
				return false;
			}
			std::sort(profiles.begin(), profiles.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
			g_state.profiles = std::move(profiles);
			g_state.cacheReady = true;
			return true;
		}

		void CacheProfile(const std::string& a_name, const Settings& a_settings)
		{
			const auto found = std::find_if(g_state.profiles.begin(), g_state.profiles.end(), [&](const auto& profile) {
				return SameProfileName(profile.name, a_name);
			});
			if (found != g_state.profiles.end()) {
				found->settings = a_settings;
			} else {
				g_state.profiles.push_back({ a_name, a_settings });
				std::sort(g_state.profiles.begin(), g_state.profiles.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
			}
		}
	}

	const Settings& GetSettings()
	{
		return g_state.settings;
	}

	const std::string& GetActiveProfile()
	{
		return g_state.activeProfile;
	}

	void LoadSettings()
	{
		{
			std::lock_guard lock{ g_state.debugMutex };
			GlobalConfig config;
			if (!ReadGlobalSettings(config) || !ReloadProfileCache()) {
				g_state.cacheReady = false;
				logger::error("Keeping current settings because the profile cache could not be refreshed");
				return;
			}
			g_state.debugLogging = config.debugLogging;
			g_state.rotationBone = config.rotationBone;
			spdlog::set_level(config.debugLogging ? spdlog::level::debug : spdlog::level::info);
		}
		g_state.settings = Settings{};
		g_state.activeProfile.clear();

		Settings loaded;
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
			g_state.activeProfile = winners.front().name;
			g_state.settings = loaded;
			logger::debug("Loaded profile '{}'", g_state.activeProfile);
		}
	}

	bool ProfileCacheReady()
	{
		return g_state.cacheReady;
	}

	std::vector<std::string> ListProfiles()
	{
		std::vector<std::string> names;
		names.reserve(g_state.profiles.size());
		for (const auto& profile : g_state.profiles) {
			names.push_back(profile.name);
		}
		return names;
	}

	bool LoadProfile(const std::string& a_name, Settings& a_settings)
	{
		if (!g_state.cacheReady) {
			logger::error("Cannot load profile '{}': profile cache is unavailable", a_name);
			return false;
		}
		const auto found = std::find_if(g_state.profiles.begin(), g_state.profiles.end(), [&](const auto& profile) {
			return SameProfileName(profile.name, a_name);
		});
		if (found == g_state.profiles.end()) {
			logger::error("Profile '{}' is not in the profile cache", a_name);
			return false;
		}
		a_settings = found->settings;
		return true;
	}

	bool SaveProfile(const std::string& a_name, const Settings& a_settings)
	{
		if (!g_state.cacheReady) {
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
		if (!g_state.cacheReady) {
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
		if (!g_state.cacheReady) {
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
		g_state.profiles.erase(std::remove_if(g_state.profiles.begin(), g_state.profiles.end(), [&](const auto& profile) {
			return SameProfileName(profile.name, a_name);
		}), g_state.profiles.end());
		return true;
	}

	bool ActivateProfile(const std::string& a_name, const Settings& a_settings)
	{
		if ((!a_name.empty() && !ValidProfileName(a_name)) || !ValidSettings(a_settings)) {
			logger::error("Cannot activate invalid profile '{}'", a_name);
			return false;
		}
		if (!g_state.cacheReady) {
			logger::error("Cannot activate profile '{}': profile cache is unavailable", a_name);
			return false;
		}
		g_state.activeProfile = a_name;
		g_state.settings = a_settings;
		return true;
	}

	bool DebugLoggingEnabled()
	{
		return g_state.debugLogging;
	}

	bool SetDebugLogging(bool a_enabled)
	{
		std::lock_guard lock{ g_state.debugMutex };
		GlobalConfig config;
		config.debugLogging = a_enabled;
		config.rotationBone = g_state.rotationBone;
		if (!WriteGlobalSettings(config)) {
			return false;
		}
		g_state.debugLogging = a_enabled;
		spdlog::set_level(a_enabled ? spdlog::level::debug : spdlog::level::info);
		return true;
	}

	std::string GetRotationBone()
	{
		std::lock_guard lock{ g_state.debugMutex };
		return g_state.rotationBone;
	}

	bool SetRotationBone(const std::string& a_bone)
	{
		if (a_bone.empty()) {
			return false;
		}
		std::lock_guard lock{ g_state.debugMutex };
		GlobalConfig config;
		config.debugLogging = g_state.debugLogging.load();
		config.rotationBone = a_bone;
		if (!WriteGlobalSettings(config)) {
			return false;
		}
		g_state.rotationBone = a_bone;
		return true;
	}

	void SetSettings(const Settings& a_settings)
	{
		g_state.settings = a_settings;
	}

#ifdef SCROLL_ZOOM_SETTINGS_TEST
	void SetTestSettingsDirectory(const std::string& a_directory)
	{
		g_testSettingsDirectory = a_directory;
	}
#endif
}
