#include "../src/Settings.h"
#include "../src/ZoomController.h"

#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>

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
			std::filesystem::remove(path / "profiles" / "Profile 1.json.tmp", error);
			std::filesystem::remove(path / "profiles" / "Profile 1.json", error);
			std::filesystem::remove(path / "profiles" / "Profile 2.json", error);
			std::filesystem::remove(path / "profiles" / "Default.json", error);
			std::filesystem::remove(path / "profiles", error);
			std::filesystem::remove(path / "master_settings.json", error);
			std::filesystem::remove(path / "active_profile.txt", error);
			std::filesystem::remove(path, error);
		}
	};
}

int main()
{
	FineZoom3::Settings settings;
	float minimum = 0.0F;
	float maximum = 0.0F;
	if (!FineZoom3::CalculateZoomBounds(1.5F, settings, minimum, maximum) ||
		minimum != 1.5F || maximum != 6.0F) {
		return 1;
	}
	settings.minZoomRatio = 0.5F;
	settings.maxZoomRatio = 2.0F;
	if (!FineZoom3::CalculateZoomBounds(2.0F, settings, minimum, maximum) ||
		minimum != 1.0F || maximum != 4.0F) {
		return 2;
	}
	settings.absoluteZoomLimits = true;
	if (!FineZoom3::CalculateZoomBounds(2.0F, settings, minimum, maximum) ||
		minimum != 0.5F || maximum != 2.0F ||
		!FineZoom3::CalculateZoomBounds(0.25F, settings, minimum, maximum) ||
		minimum != 0.5F || maximum != 2.0F ||
		!FineZoom3::CalculateZoomBounds(std::numeric_limits<float>::max(), settings, minimum, maximum) ||
		minimum != 0.5F || maximum != 2.0F ||
		FineZoom3::CalculateZoomBounds(0.0F, settings, minimum, maximum)) {
		return 37;
	}
	settings.absoluteZoomLimits = false;
	settings.minZoomRatio = 3.0F;
	if (FineZoom3::ValidSettings(settings)) {
		return 3;
	}
	settings.minZoomRatio = 0.5F;
	settings.zoomStep = 0.0F;
	if (FineZoom3::ValidSettings(settings)) {
		return 4;
	}
	settings.zoomStep = 0.5F;
	settings.pitch = std::numeric_limits<float>::quiet_NaN();
	if (FineZoom3::ValidSettings(settings)) {
		return 5;
	}
	settings.pitch = 181.0F;
	if (FineZoom3::ValidSettings(settings)) {
		return 6;
	}
	settings.pitch = 0.0F;
	settings.offsetZ = std::numeric_limits<float>::infinity();
	if (FineZoom3::ValidSettings(settings)) {
		return 7;
	}
	settings.offsetZ = 0.0F;
	if (FineZoom3::CalculateZoomBounds(0.0F, settings, minimum, maximum) ||
		FineZoom3::CalculateZoomBounds(std::numeric_limits<float>::max(), settings, minimum, maximum)) {
		return 8;
	}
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
	std::stringstream saved;
	FineZoom3::WriteSettings(saved, settings);
	FineZoom3::Settings loaded;
	if (!FineZoom3::ReadSettings(saved, loaded) ||
		loaded.zoomStep != settings.zoomStep || loaded.minZoomRatio != settings.minZoomRatio ||
		loaded.maxZoomRatio != settings.maxZoomRatio || loaded.offsetX != settings.offsetX ||
		loaded.offsetY != settings.offsetY || loaded.offsetZ != settings.offsetZ ||
		loaded.yaw != settings.yaw || loaded.pitch != settings.pitch || loaded.roll != settings.roll ||
		loaded.staticOptics != settings.staticOptics || loaded.absoluteZoomLimits != settings.absoluteZoomLimits ||
		loaded.seeThroughScopes != settings.seeThroughScopes) {
		return 9;
	}
	const std::string legacyJson =
		"{\"zoomStep\":0.5,\"minZoomRatio\":1,\"maxZoomRatio\":4,"
		"\"offsetX\":0,\"offsetY\":0,\"offsetZ\":0,\"yaw\":0,\"pitch\":0,\"roll\":0}";
	std::istringstream legacy(legacyJson);
	if (!FineZoom3::ReadSettings(legacy, loaded) || !loaded.staticOptics || loaded.absoluteZoomLimits ||
		!loaded.seeThroughScopes) {
		return 31;
	}
	const std::string fields = legacyJson.substr(1);
	std::istringstream enabled("{\"staticOptics\":true," + fields);
	if (!FineZoom3::ReadSettings(enabled, loaded) || !loaded.staticOptics || loaded.absoluteZoomLimits) {
		return 32;
	}
	std::stringstream enabledSaved;
	FineZoom3::WriteSettings(enabledSaved, loaded);
	FineZoom3::Settings enabledReloaded;
	if (!FineZoom3::ReadSettings(enabledSaved, enabledReloaded) || !enabledReloaded.staticOptics ||
		enabledReloaded.absoluteZoomLimits || !enabledReloaded.seeThroughScopes) {
		return 36;
	}
	std::istringstream absoluteFirst("{\"absoluteZoomLimits\":true,\"staticOptics\":false," + fields);
	if (!FineZoom3::ReadSettings(absoluteFirst, loaded) || !loaded.absoluteZoomLimits || loaded.staticOptics) {
		return 38;
	}
	std::istringstream invalidFlag("{\"staticOptics\":0," + fields);
	std::istringstream duplicateFlag("{\"staticOptics\":true,\"staticOptics\":false," + fields);
	std::istringstream invalidAbsolute("{\"absoluteZoomLimits\":\"true\"," + fields);
	std::istringstream duplicateAbsolute("{\"absoluteZoomLimits\":true,\"absoluteZoomLimits\":false," + fields);
	std::istringstream invalidSts("{\"seeThroughScopes\":0," + fields);
	std::istringstream duplicateSts("{\"seeThroughScopes\":true,\"seeThroughScopes\":false," + fields);
	std::istringstream trailingComma(legacyJson.substr(0, legacyJson.size() - 1) + ",}");
	if (FineZoom3::ReadSettings(invalidFlag, loaded) || FineZoom3::ReadSettings(duplicateFlag, loaded) ||
		FineZoom3::ReadSettings(invalidAbsolute, loaded) || FineZoom3::ReadSettings(duplicateAbsolute, loaded) ||
		FineZoom3::ReadSettings(invalidSts, loaded) || FineZoom3::ReadSettings(duplicateSts, loaded) ||
		FineZoom3::ReadSettings(trailingComma, loaded)) {
		return 33;
	}
	bool wasSighted = false;
	bool wasEnabled = true;
	using Action = FineZoom3::SeeThroughScopesAction;
	if (FineZoom3::GetSeeThroughScopesAction(false, false, wasSighted, wasEnabled) != Action::kNone ||
		FineZoom3::GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled) != Action::kPrevent ||
		FineZoom3::GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled) != Action::kNone ||
		FineZoom3::GetSeeThroughScopesAction(true, true, wasSighted, wasEnabled) != Action::kRestore ||
		FineZoom3::GetSeeThroughScopesAction(true, true, wasSighted, wasEnabled) != Action::kNone ||
		FineZoom3::GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled) != Action::kPrevent ||
		FineZoom3::GetSeeThroughScopesAction(false, true, wasSighted, wasEnabled) != Action::kNone ||
		FineZoom3::GetSeeThroughScopesAction(true, true, wasSighted, wasEnabled) != Action::kNone) {
		return 39;
	}
	float modelFov = 70.0F;
	if (!FineZoom3::RestoreOwnedModelFov(true, true, 80.0F, 70.0F, &modelFov, 0.001F) ||
		modelFov != 80.0F) {
		return 34;
	}
	modelFov = 75.0F;
	if (!FineZoom3::RestoreOwnedModelFov(true, true, 80.0F, 70.0F, &modelFov, 0.001F) ||
		modelFov != 75.0F || FineZoom3::RestoreOwnedModelFov(true, true, 80.0F, 70.0F, nullptr, 0.001F) ||
		!FineZoom3::RestoreOwnedModelFov(false, true, 80.0F, 70.0F, nullptr, 0.001F)) {
		return 35;
	}
	loaded = settings;
	std::istringstream malformed("{\"zoomStep\":0.5}");
	if (FineZoom3::ReadSettings(malformed, loaded) || loaded.yaw != settings.yaw) {
		return 10;
	}
	std::stringstream extraSource;
	FineZoom3::WriteSettings(extraSource, settings);
	std::istringstream extra(extraSource.str() + "extra");
	if (FineZoom3::ReadSettings(extra, loaded)) {
		return 11;
	}
	if (!FineZoom3::ValidProfileName("Long Range-1_a") || FineZoom3::ValidProfileName("") ||
		FineZoom3::ValidProfileName("..\\evil") || FineZoom3::ValidProfileName(" padded") ||
		FineZoom3::ValidProfileName(std::string(65, 'a'))) {
		return 12;
	}
	if (FineZoom3::NextProfileName({}) != "Profile 1" ||
		FineZoom3::NextProfileName({ "profile 1", "Profile 3" }) != "Profile 2" ||
		FineZoom3::NextProfileName({ "Profile 1", "Profile 2" }) != "Profile 3") {
		return 13;
	}
	if (FineZoom3::ProfileDisplayName(FineZoom3::kMasterProfile) != "Default" ||
		FineZoom3::ProfileDisplayName("default") != "default (profile)") {
		return 25;
	}
	TestDirectory directory{ std::filesystem::temp_directory_path() /
		("scroll-zoom-settings-test-" + std::to_string(::GetCurrentProcessId())) };
	std::error_code error;
	if (!std::filesystem::create_directory(directory.path, error)) {
		return 14;
	}
	directory.owned = true;
	FineZoom3::SetTestSettingsDirectory(directory.path.string());
	FineZoom3::LoadSettings();
	if (FineZoom3::GetActiveProfile() != FineZoom3::kMasterProfile ||
		FineZoom3::ListProfiles() != std::vector<std::string>{ FineZoom3::kMasterProfile }) {
		return 15;
	}
	FineZoom3::Settings master;
	master.yaw = 23.0F;
	if (!FineZoom3::SaveProfile(FineZoom3::kMasterProfile, master) ||
		FineZoom3::DeleteProfile("MASTER SETTINGS") ||
		FineZoom3::CreateProfile("master settings", FineZoom3::Settings{}) ||
		FineZoom3::CreateProfile("DEFAULT", FineZoom3::Settings{})) {
		return 16;
	}
	const FineZoom3::Settings defaults;
	if (!defaults.staticOptics || defaults.absoluteZoomLimits || !defaults.seeThroughScopes ||
		!FineZoom3::CreateProfile("Profile 1", defaults) ||
		FineZoom3::CreateProfile("profile 1", master) ||
		!FineZoom3::LoadProfile("Profile 1", loaded) ||
		loaded.yaw != defaults.yaw || loaded.zoomStep != defaults.zoomStep ||
		!FineZoom3::ActivateProfile("Profile 1", loaded)) {
		return 17;
	}
	auto edited = settings;
	edited.pitch = 42.0F;
	if (!FineZoom3::SaveProfile(FineZoom3::GetActiveProfile(), edited)) {
		return 18;
	}
	FineZoom3::LoadSettings();
	if (FineZoom3::GetActiveProfile() != "Profile 1" || FineZoom3::GetSettings().pitch != 42.0F ||
		!FineZoom3::LoadProfile(FineZoom3::kMasterProfile, loaded) || loaded.yaw != 23.0F ||
		loaded.pitch != 0.0F) {
		return 19;
	}
	edited.pitch = 84.0F;
	FineZoom3::SetSettings(edited);
	FineZoom3::LoadSettings();
	if (FineZoom3::GetSettings().pitch != 42.0F) {
		return 26;
	}
	FineZoom3::SetSettings(edited);
	if (!FineZoom3::CreateProfile("Profile 2", FineZoom3::GetSettings()) ||
		!FineZoom3::ActivateProfile("Profile 2", FineZoom3::GetSettings())) {
		return 27;
	}
	FineZoom3::LoadSettings();
	const auto& duplicate = FineZoom3::GetSettings();
	if (FineZoom3::GetActiveProfile() != "Profile 2" || duplicate.pitch != 84.0F ||
		duplicate.zoomStep != edited.zoomStep || duplicate.minZoomRatio != edited.minZoomRatio ||
		duplicate.maxZoomRatio != edited.maxZoomRatio || duplicate.offsetX != edited.offsetX ||
		duplicate.offsetY != edited.offsetY || duplicate.offsetZ != edited.offsetZ ||
		duplicate.yaw != edited.yaw || duplicate.roll != edited.roll || duplicate.staticOptics != edited.staticOptics ||
		duplicate.absoluteZoomLimits != edited.absoluteZoomLimits || duplicate.seeThroughScopes != edited.seeThroughScopes ||
		!FineZoom3::LoadProfile("Profile 1", loaded) || loaded.pitch != 42.0F) {
		return 28;
	}
	{
		std::ofstream legacyDefault(directory.path / "profiles" / "Default.json");
		FineZoom3::WriteSettings(legacyDefault, edited);
	}
	if (!FineZoom3::LoadProfile("Default", loaded) || loaded.pitch != 84.0F ||
		!FineZoom3::LoadProfile(FineZoom3::kMasterProfile, loaded) || loaded.yaw != 23.0F ||
		!FineZoom3::ActivateProfile("Default", edited)) {
		return 29;
	}
	FineZoom3::LoadSettings();
	if (FineZoom3::GetActiveProfile() != "Default" || FineZoom3::GetSettings().pitch != 84.0F ||
		!FineZoom3::DeleteProfile("Default")) {
		return 30;
	}
	if (!FineZoom3::ActivateProfile("Missing profile", defaults)) {
		return 23;
	}
	FineZoom3::LoadSettings();
	if (FineZoom3::GetActiveProfile() != FineZoom3::kMasterProfile || FineZoom3::GetSettings().yaw != 23.0F) {
		return 24;
	}
	if (!FineZoom3::ActivateProfile(FineZoom3::kMasterProfile, loaded)) {
		return 20;
	}
	FineZoom3::LoadSettings();
	if (FineZoom3::GetActiveProfile() != FineZoom3::kMasterProfile || FineZoom3::GetSettings().yaw != 23.0F ||
		!FineZoom3::LoadProfile("Profile 1", loaded) || loaded.pitch != 42.0F) {
		return 21;
	}
	if (!FineZoom3::DeleteProfile("Profile 1") || !FineZoom3::DeleteProfile("Profile 2") ||
		FineZoom3::ListProfiles() != std::vector<std::string>{ FineZoom3::kMasterProfile }) {
		return 22;
	}
	return 0;
}
