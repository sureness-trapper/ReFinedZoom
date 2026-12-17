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
		using namespace ReFinedZoom;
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
		ReFinedZoom::SetTestSettingsDirectory(directory.path.string());
		ReFinedZoom::LoadSettings();
		const ReFinedZoom::Settings defaults;
		TEST_REQUIRE_FALSE(!ReFinedZoom::GetActiveProfile().empty() || !ReFinedZoom::ListProfiles().empty() ||
			ReFinedZoom::GetSettings().yaw != defaults.yaw ||
			ReFinedZoom::GetSettings().zoomStep != defaults.zoomStep ||
			!ReFinedZoom::GetSettings().seeThroughScopes);
		TEST_REQUIRE_FALSE(!ReFinedZoom::CreateProfile("Master settings", defaults) ||
			!ReFinedZoom::CreateProfile("Default", defaults) ||
			!ReFinedZoom::ActivateProfile("Master settings", defaults));
		ReFinedZoom::LoadSettings();
		TEST_REQUIRE_FALSE(ReFinedZoom::GetActiveProfile() != "Default" ||
			!ReFinedZoom::DeleteProfile("Master settings") || !ReFinedZoom::DeleteProfile("Default") ||
			!ReFinedZoom::ActivateProfile("", defaults));
		TEST_REQUIRE_FALSE(!defaults.staticOptics || defaults.absoluteZoomLimits || !defaults.seeThroughScopes || defaults.rememberZoomLevel ||
			!ReFinedZoom::CreateProfile("Profile 1", defaults) ||
			ReFinedZoom::CreateProfile("profile 1", defaults) ||
			!ReFinedZoom::LoadProfile("Profile 1", loaded) ||
			loaded.yaw != defaults.yaw || loaded.zoomStep != defaults.zoomStep ||
			!ReFinedZoom::ActivateProfile("Profile 1", loaded));
		auto edited = settings;
		edited.pitch = 42.0F;
		TEST_REQUIRE_FALSE(!ReFinedZoom::SaveProfile(ReFinedZoom::GetActiveProfile(), edited));
		ReFinedZoom::LoadSettings();
		TEST_REQUIRE_FALSE(ReFinedZoom::GetActiveProfile() != "Profile 1" || ReFinedZoom::GetSettings().pitch != 42.0F ||
			!ReFinedZoom::GetSettings().rememberZoomLevel);
		edited.pitch = 84.0F;
		ReFinedZoom::SetSettings(edited);
		ReFinedZoom::LoadSettings();
		TEST_REQUIRE_FALSE(ReFinedZoom::GetSettings().pitch != 42.0F);
		ReFinedZoom::SetSettings(edited);
		TEST_REQUIRE_FALSE(!ReFinedZoom::CreateProfile("Profile 2", ReFinedZoom::GetSettings()) ||
			!ReFinedZoom::ActivateProfile("Profile 2", ReFinedZoom::GetSettings()));
		ReFinedZoom::LoadSettings();
		Settings duplicate;
		TEST_REQUIRE_FALSE(ReFinedZoom::GetActiveProfile() != "Profile 1" || !ReFinedZoom::LoadProfile("Profile 2", duplicate) ||
			duplicate.pitch != 84.0F ||
			duplicate.zoomStep != edited.zoomStep || duplicate.minZoomRatio != edited.minZoomRatio ||
			duplicate.maxZoomRatio != edited.maxZoomRatio || duplicate.offsetX != edited.offsetX ||
			duplicate.offsetY != edited.offsetY || duplicate.offsetZ != edited.offsetZ ||
			duplicate.yaw != edited.yaw || duplicate.roll != edited.roll || duplicate.staticOptics != edited.staticOptics ||
			duplicate.absoluteZoomLimits != edited.absoluteZoomLimits || duplicate.seeThroughScopes != edited.seeThroughScopes ||
			duplicate.rememberZoomLevel != edited.rememberZoomLevel ||
			!ReFinedZoom::LoadProfile("Profile 1", loaded) || loaded.pitch != 42.0F);
		TEST_REQUIRE_FALSE(!ReFinedZoom::CreateProfile("Default", edited));
		TEST_REQUIRE_FALSE(!ReFinedZoom::LoadProfile("Default", loaded) || loaded.pitch != 84.0F ||
			!ReFinedZoom::ActivateProfile("Default", edited));
		ReFinedZoom::LoadSettings();
		TEST_REQUIRE_FALSE(ReFinedZoom::GetActiveProfile() != "Default" || ReFinedZoom::GetSettings().pitch != 84.0F ||
			!ReFinedZoom::DeleteProfile("Default"));
		TEST_REQUIRE_FALSE(!ReFinedZoom::ActivateProfile("Missing profile", defaults));
		ReFinedZoom::LoadSettings();
		TEST_REQUIRE_FALSE(ReFinedZoom::GetActiveProfile() != "Profile 1" || ReFinedZoom::GetSettings().pitch != 42.0F);
		TEST_REQUIRE_FALSE(!ReFinedZoom::ActivateProfile("Master settings", defaults));
		ReFinedZoom::LoadSettings();
		TEST_REQUIRE_FALSE(ReFinedZoom::GetActiveProfile() != "Profile 1" ||
			!ReFinedZoom::LoadProfile("Profile 1", loaded) || loaded.pitch != 42.0F);
		TEST_REQUIRE_FALSE(!ReFinedZoom::DeleteProfile("Profile 1") || !ReFinedZoom::DeleteProfile("Profile 2") ||
			!ReFinedZoom::ListProfiles().empty() || !ReFinedZoom::ActivateProfile("", defaults));
		ReFinedZoom::LoadSettings();
		TEST_REQUIRE_FALSE(!ReFinedZoom::GetActiveProfile().empty() || ReFinedZoom::GetSettings().pitch != defaults.pitch);
		withRules.yaw = 23.0F;
		TEST_REQUIRE_FALSE(!ReFinedZoom::CreateProfile("Rules", withRules) || !ReFinedZoom::LoadProfile("Rules", restoredRules) ||
			restoredRules.weaponRules.size() != 2 ||
			!SameProfileForm(restoredRules.weaponRules[0].weapon, matching.weapon));
		TEST_REQUIRE_FALSE(!ActivateProfile("Rules", restoredRules) || GetSettings().yaw != 23.0F ||
			SelectProfileUpdate(noMatches, GetActiveProfile(), GetSettings().layer, true).action != ProfileUpdateAction::kDefaults ||
			!ActivateProfile("", Settings{}) || !GetActiveProfile().empty() ||
			GetSettings().yaw != defaults.yaw || !GetSettings().weaponRules.empty() ||
			!LoadProfile("Rules", restoredRules) || restoredRules.yaw != 23.0F);
		ReFinedZoom::LoadSettings();
		TEST_REQUIRE_FALSE(!ReFinedZoom::GetActiveProfile().empty() || !ReFinedZoom::DeleteProfile("Rules"));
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
		// Invalid profile is skipped; valid profiles still load.
		TEST_REQUIRE_FALSE(!ProfileCacheReady() || !LoadProfile("External", loaded) ||
			loaded.pitch != defaults.pitch || ListProfiles().size() != 1);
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
			global << "{\"debugLogging\":true,\"rotationBone\":\"Chest\"}\n";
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
			global << "{\"debugLogging\":false,\"rotationBone\":\"Chest\"}\n";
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
		{
			std::ifstream persistedGlobal(globalPath);
			GlobalConfig persistedConfig;
			TEST_REQUIRE_FALSE(!concurrentSuccess || !ReadGlobalConfig(persistedGlobal, persistedConfig) ||
				persistedConfig.debugLogging != DebugLoggingEnabled() ||
				spdlog::get_level() != (persistedConfig.debugLogging ? spdlog::level::debug : spdlog::level::info));
		}
		// rotationBone is mandatory: an explicit value round-trips, and a missing one
		// fails the read while keeping the previously loaded value.
		{
			std::ofstream global(globalPath);
			global << "{\"debugLogging\":false,\"rotationBone\":\"Chest [Tall]\"}\n";
		}
		LoadSettings();
		TEST_REQUIRE_FALSE(GetRotationBone() != "Chest [Tall]" || GetRotationBone().empty() || !ProfileCacheReady());
		{
			std::ofstream global(globalPath);
			global << "{\"debugLogging\":false}\n";
		}
		LoadSettings();
		TEST_REQUIRE_FALSE(ProfileCacheReady() || GetRotationBone() != "Chest [Tall]");
		{
			std::ofstream global(globalPath);
			global << "{\"debugLogging\":false,\"rotationBone\":\"Chest\"}\n";
		}
		LoadSettings();
		TEST_REQUIRE_FALSE(GetRotationBone() != kDefaultRotationBone || !ProfileCacheReady());
		// SetRotationBone persists immediately; an empty value is rejected and keeps the prior bone.
		const bool setOk = SetRotationBone("Spine2");
		const bool emptyRejected = !SetRotationBone("");
		TEST_REQUIRE_FALSE(!setOk || GetRotationBone() != "Spine2" || !emptyRejected ||
			GetRotationBone() != "Spine2");
		return true;
	}
}
