#include "TestSupport.h"

#include "../src/ProfileRules.h"
#include "../src/Settings.h"
#include "../src/SettingsIO.h"

#include <atomic>
#include <barrier>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <Windows.h>

namespace
{
	struct TestDirectory
	{
		std::filesystem::path path;
		bool owned{ false };
		~TestDirectory()
		{
			if (!owned) {
				return;
			}
			std::error_code error;
			const auto profiles = path / "refined_zoom";
			for (const char* name : { "Profile 1.json.tmp", "Profile 1.json", "Profile 2.json", "Default.json",
					 "Master settings.json", "Broken.json", "Rules.json", "Cache.json", "cache.json.tmp",
					 "External.json", "Debug.json" }) {
				std::filesystem::remove(profiles / name, error);
			}
			std::filesystem::remove(profiles, error);
			std::filesystem::remove(path / "refined_zoom.json", error);
			std::filesystem::remove(path / "refined_zoom.json.tmp", error);
			std::filesystem::remove(path, error);
		}
	};
}

namespace SettingsTests
{
	bool ProfilePersistence()
	{
		using namespace FineZoom3;
		Settings settings;
		settings.zoomStep = 0.125F;
		settings.offsetX = -2.25F;
		settings.offsetY = 3.5F;
		settings.offsetZ = 4.75F;
		settings.yaw = 17.0F;
		settings.pitch = -25.0F;
		settings.roll = 42.0F;
		settings.staticOptics = false;
		settings.absoluteZoomLimits = true;
		settings.seeThroughScopes = false;
		settings.rememberZoomLevel = true;
		settings.layer = -3;
		settings.priority = -7;
		Settings loaded;
		ProfileWeaponRule matching{
			{ "weapons.ESP", 0x123 },
			{ { "optics.esm", 0x456 }, { "WEAPONS.esp", 0x789 } }
		};
		Settings withRules;
		withRules.weaponRules = { matching, { { "Another.esl", 0xABC }, {} } };
		Settings restoredRules;
		const std::vector<ProfileCandidate> unmatchedCandidates{
			{ "Missing", { 0, 0, { withRules.weaponRules.front() } } }
		};
		const auto noMatches = WinningProfileLayers(unmatchedCandidates, {});
		TestDirectory directory{ std::filesystem::temp_directory_path() /
			("scroll-zoom-settings-test-" + std::to_string(::GetCurrentProcessId())) };
		std::error_code error;
		TEST_REQUIRE_FALSE(!std::filesystem::create_directory(directory.path, error));
		directory.owned = true;
		FineZoom3::SetTestSettingsDirectory(directory.path.string());
		FineZoom3::LoadSettings();
		const FineZoom3::Settings defaults;
		TEST_REQUIRE_FALSE(!FineZoom3::GetActiveProfile().empty() || !FineZoom3::ListProfiles().empty() ||
			FineZoom3::GetSettings().yaw != defaults.yaw ||
			FineZoom3::GetSettings().zoomStep != defaults.zoomStep ||
			!FineZoom3::GetSettings().seeThroughScopes);
		TEST_REQUIRE_FALSE(!FineZoom3::CreateProfile("Master settings", defaults) ||
			!FineZoom3::CreateProfile("Default", defaults) ||
			!FineZoom3::ActivateProfile("Master settings", defaults));
		FineZoom3::LoadSettings();
		TEST_REQUIRE_FALSE(FineZoom3::GetActiveProfile() != "Default" ||
			!FineZoom3::DeleteProfile("Master settings") || !FineZoom3::DeleteProfile("Default") ||
			!FineZoom3::ActivateProfile("", defaults));
		TEST_REQUIRE_FALSE(!defaults.staticOptics || defaults.absoluteZoomLimits || !defaults.seeThroughScopes || defaults.rememberZoomLevel ||
			!FineZoom3::CreateProfile("Profile 1", defaults) ||
			FineZoom3::CreateProfile("profile 1", defaults) ||
			!FineZoom3::LoadProfile("Profile 1", loaded) ||
			loaded.yaw != defaults.yaw || loaded.zoomStep != defaults.zoomStep ||
			!FineZoom3::ActivateProfile("Profile 1", loaded));
		auto edited = settings;
		edited.pitch = 42.0F;
		TEST_REQUIRE_FALSE(!FineZoom3::SaveProfile(FineZoom3::GetActiveProfile(), edited));
		FineZoom3::LoadSettings();
		TEST_REQUIRE_FALSE(FineZoom3::GetActiveProfile() != "Profile 1" || FineZoom3::GetSettings().pitch != 42.0F ||
			!FineZoom3::GetSettings().rememberZoomLevel);
		edited.pitch = 84.0F;
		FineZoom3::SetSettings(edited);
		FineZoom3::LoadSettings();
		TEST_REQUIRE_FALSE(FineZoom3::GetSettings().pitch != 42.0F);
		FineZoom3::SetSettings(edited);
		TEST_REQUIRE_FALSE(!FineZoom3::CreateProfile("Profile 2", FineZoom3::GetSettings()) ||
			!FineZoom3::ActivateProfile("Profile 2", FineZoom3::GetSettings()));
		FineZoom3::LoadSettings();
		Settings duplicate;
		TEST_REQUIRE_FALSE(FineZoom3::GetActiveProfile() != "Profile 1" || !FineZoom3::LoadProfile("Profile 2", duplicate) ||
			duplicate.pitch != 84.0F ||
			duplicate.zoomStep != edited.zoomStep || duplicate.minZoomRatio != edited.minZoomRatio ||
			duplicate.maxZoomRatio != edited.maxZoomRatio || duplicate.offsetX != edited.offsetX ||
			duplicate.offsetY != edited.offsetY || duplicate.offsetZ != edited.offsetZ ||
			duplicate.yaw != edited.yaw || duplicate.roll != edited.roll || duplicate.staticOptics != edited.staticOptics ||
			duplicate.absoluteZoomLimits != edited.absoluteZoomLimits || duplicate.seeThroughScopes != edited.seeThroughScopes ||
			duplicate.rememberZoomLevel != edited.rememberZoomLevel ||
			!FineZoom3::LoadProfile("Profile 1", loaded) || loaded.pitch != 42.0F);
		TEST_REQUIRE_FALSE(!FineZoom3::CreateProfile("Default", edited));
		TEST_REQUIRE_FALSE(!FineZoom3::LoadProfile("Default", loaded) || loaded.pitch != 84.0F ||
			!FineZoom3::ActivateProfile("Default", edited));
		FineZoom3::LoadSettings();
		TEST_REQUIRE_FALSE(FineZoom3::GetActiveProfile() != "Default" || FineZoom3::GetSettings().pitch != 84.0F ||
			!FineZoom3::DeleteProfile("Default"));
		TEST_REQUIRE_FALSE(!FineZoom3::ActivateProfile("Missing profile", defaults));
		FineZoom3::LoadSettings();
		TEST_REQUIRE_FALSE(FineZoom3::GetActiveProfile() != "Profile 1" || FineZoom3::GetSettings().pitch != 42.0F);
		TEST_REQUIRE_FALSE(!FineZoom3::ActivateProfile("Master settings", defaults));
		FineZoom3::LoadSettings();
		TEST_REQUIRE_FALSE(FineZoom3::GetActiveProfile() != "Profile 1" ||
			!FineZoom3::LoadProfile("Profile 1", loaded) || loaded.pitch != 42.0F);
		TEST_REQUIRE_FALSE(!FineZoom3::DeleteProfile("Profile 1") || !FineZoom3::DeleteProfile("Profile 2") ||
			!FineZoom3::ListProfiles().empty() || !FineZoom3::ActivateProfile("", defaults));
		FineZoom3::LoadSettings();
		TEST_REQUIRE_FALSE(!FineZoom3::GetActiveProfile().empty() || FineZoom3::GetSettings().pitch != defaults.pitch);
		withRules.yaw = 23.0F;
		TEST_REQUIRE_FALSE(!FineZoom3::CreateProfile("Rules", withRules) || !FineZoom3::LoadProfile("Rules", restoredRules) ||
			restoredRules.weaponRules.size() != 2 ||
			!SameProfileForm(restoredRules.weaponRules[0].weapon, matching.weapon));
		TEST_REQUIRE_FALSE(!ActivateProfile("Rules", restoredRules) || GetSettings().yaw != 23.0F ||
			SelectProfileUpdate(noMatches, GetActiveProfile(), GetSettings().layer, true).action != ProfileUpdateAction::kDefaults ||
			!ActivateProfile("", Settings{}) || !GetActiveProfile().empty() ||
			GetSettings().yaw != defaults.yaw || !GetSettings().weaponRules.empty() ||
			!LoadProfile("Rules", restoredRules) || restoredRules.yaw != 23.0F);
		FineZoom3::LoadSettings();
		TEST_REQUIRE_FALSE(!FineZoom3::GetActiveProfile().empty() || !FineZoom3::DeleteProfile("Rules"));
		Settings cached = defaults;
		cached.pitch = 11.0F;
		TEST_REQUIRE_FALSE(!CreateProfile("Cache", cached) || !LoadProfile("Cache", loaded) || loaded.pitch != 11.0F);
		cached.pitch = 22.0F;
		TEST_REQUIRE_FALSE(!SaveProfile("Cache", cached) || !LoadProfile("Cache", loaded) || loaded.pitch != 22.0F ||
			CreateProfile("cache", defaults));
		auto invalidSettings = cached;
		invalidSettings.pitch = 181.0F;
		TEST_REQUIRE_FALSE(SaveProfile("Cache", invalidSettings) || !LoadProfile("Cache", loaded) || loaded.pitch != 22.0F);
		const auto cachePath = directory.path / "refined_zoom" / "Cache.json";
		const auto externalPath = directory.path / "refined_zoom" / "External.json";
		cached.pitch = 33.0F;
		{
			std::ofstream externalEdit(cachePath);
			WriteSettings(externalEdit, cached);
			std::ofstream externalProfile(externalPath);
			WriteSettings(externalProfile, defaults);
		}
		TEST_REQUIRE_FALSE(!LoadProfile("Cache", loaded) || loaded.pitch != 22.0F ||
			ListProfiles().size() != 1 || LoadProfile("External", loaded));
		LoadSettings();
		TEST_REQUIRE_FALSE(!ProfileCacheReady() || !LoadProfile("Cache", loaded) || loaded.pitch != 33.0F ||
			ListProfiles().size() != 2 || !LoadProfile("External", loaded));
		SetSettings(cached);
		{
			std::ofstream invalid(cachePath);
			invalid << "invalid json";
		}
		LoadSettings();
		TEST_REQUIRE_FALSE(ProfileCacheReady() || GetSettings().pitch != 33.0F ||
			LoadProfile("External", loaded) || ListProfiles().size() != 2);
		{
			std::ofstream repaired(cachePath);
			WriteSettings(repaired, cached);
		}
		LoadSettings();
		TEST_REQUIRE_FALSE(!ProfileCacheReady() || !LoadProfile("Cache", loaded) || loaded.pitch != 33.0F);
		std::filesystem::remove(cachePath, error);
		TEST_REQUIRE_FALSE(error || DeleteProfile("Cache") || !LoadProfile("Cache", loaded) || loaded.pitch != 33.0F);
		{
			std::ofstream restored(cachePath);
			WriteSettings(restored, cached);
		}
		TEST_REQUIRE_FALSE(!DeleteProfile("Cache") || !DeleteProfile("External") || !ListProfiles().empty());
		const auto globalPath = directory.path / "refined_zoom.json";
		{
			std::ofstream global(globalPath);
			global << "{\"debugLogging\":true}\n";
		}
		LoadSettings();
		TEST_REQUIRE_FALSE(!ProfileCacheReady() || spdlog::get_level() != spdlog::level::debug ||
			!CreateProfile("Debug", defaults) || !ActivateProfile("Debug", defaults));
		TEST_REQUIRE_FALSE(!SetDebugLogging(false) || DebugLoggingEnabled() || spdlog::get_level() != spdlog::level::info ||
			!SetDebugLogging(true) || !DebugLoggingEnabled() || spdlog::get_level() != spdlog::level::debug);
		{
			std::ifstream global(globalPath);
			std::stringstream contents;
			contents << global.rdbuf();
			TEST_REQUIRE_FALSE(contents.str().find("\"debugLogging\": true") == std::string::npos ||
				contents.str().find("activeProfile") != std::string::npos);
		}
		LoadSettings();
		TEST_REQUIRE_FALSE(GetActiveProfile() != "Debug" || spdlog::get_level() != spdlog::level::debug ||
			!ActivateProfile("", defaults) || !DeleteProfile("Debug"));
		{
			std::ofstream global(globalPath);
			global << "{\"debugLogging\":\"yes\"}\n";
		}
		LoadSettings();
		TEST_REQUIRE_FALSE(ProfileCacheReady() || ActivateProfile("", defaults));
		{
			std::ifstream global(globalPath);
			std::stringstream contents;
			contents << global.rdbuf();
			TEST_REQUIRE_FALSE(contents.str().find("\"yes\"") == std::string::npos);
		}
		{
			std::ofstream global(globalPath);
			global << "{\"debugLogging\":false}\n";
		}
		LoadSettings();
		TEST_REQUIRE_FALSE(!ProfileCacheReady() || spdlog::get_level() != spdlog::level::info);
		std::atomic<bool> concurrentSuccess{ true };
		std::barrier sync{ 2 };
		std::thread loader([&] {
			for (int i = 0; i < 64; ++i) {
				sync.arrive_and_wait();
				LoadSettings();
				if (!ProfileCacheReady()) {
					concurrentSuccess = false;
				}
				sync.arrive_and_wait();
			}
		});
		std::thread toggler([&] {
			for (int i = 0; i < 64; ++i) {
				sync.arrive_and_wait();
				if (!SetDebugLogging(i % 2 == 0)) {
					concurrentSuccess = false;
				}
				sync.arrive_and_wait();
			}
		});
		loader.join();
		toggler.join();
		std::ifstream persistedGlobal(globalPath);
		bool persistedDebug = false;
		TEST_REQUIRE_FALSE(!concurrentSuccess || !ReadDebugLogging(persistedGlobal, persistedDebug) ||
			persistedDebug != DebugLoggingEnabled() ||
			spdlog::get_level() != (persistedDebug ? spdlog::level::debug : spdlog::level::info));
		return true;
	}
}
