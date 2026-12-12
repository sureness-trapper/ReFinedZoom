#include "../src/Settings.h"
#include "../src/SettingsIO.h"
#include "../src/CameraOffset.h"
#include "../src/ProfileRules.h"
#include "../src/PluginUI.h"
#include "../src/ZoomController.h"

#include <atomic>
#include <barrier>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <thread>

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

int main()
{
	using namespace FineZoom3;
	if (AimTransitionFraction(0.0F, 2.0F) != 0.0F ||
		AimTransitionFraction(1.0F, 2.0F) != 0.5F ||
		AimTransitionFraction(2.0F, 2.0F) != 1.0F ||
		AimTransitionFraction(3.0F, 2.0F) != 1.0F ||
		AimTransitionFraction(-1.0F, 2.0F) != 0.0F ||
		AimTransitionFraction(0.0F, 0.0F) != 1.0F ||
		AimTransitionFraction(0.0F, -1.0F) != 1.0F ||
		AimTransitionFraction(0.0F, std::numeric_limits<float>::quiet_NaN()) != 1.0F) {
		return 80;
	}
	AimPoseTransition poseTransition;
	const AimPose firstPose{ 2.0F, 4.0F, 6.0F, 8.0F, 10.0F, 12.0F };
	const AimPose secondPose{ -2.0F, 8.0F, 0.0F, -8.0F, 0.0F, 20.0F };
	poseTransition.SetTarget(firstPose, 0.0, 2.0F);
	if (poseTransition.Current(0.0) != AimPose{} ||
		poseTransition.Current(1.0) != AimPose{ 1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F }) {
		return 81;
	}
	poseTransition.SetTarget(secondPose, 1.0, 2.0F);
	if (poseTransition.Current(1.0) != AimPose{ 1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F } ||
		poseTransition.Current(2.0) != AimPose{ -0.5F, 5.0F, 1.5F, -2.0F, 2.5F, 13.0F }) {
		return 82;
	}
	poseTransition.SetTarget({}, 2.0, 2.0F);
	const AimPose halfwayOut{ -0.25F, 2.5F, 0.75F, -1.0F, 1.25F, 6.5F };
	if (poseTransition.Current(3.0) != halfwayOut || poseTransition.Finished(3.0)) {
		return 83;
	}
	poseTransition.SetTarget(firstPose, 3.0, 2.0F);
	if (poseTransition.Current(3.0) != halfwayOut ||
		poseTransition.Current(5.0) != firstPose || !poseTransition.Finished(5.0)) {
		return 84;
	}
	poseTransition.SetTarget({}, 5.0, 2.0F);
	if (poseTransition.Current(7.0) != AimPose{} || !poseTransition.Finished(7.0)) {
		return 85;
	}
	poseTransition.SetTarget(firstPose, 7.0, 0.0F);
	if (poseTransition.Current(7.0) != firstPose || !poseTransition.Finished(7.0)) {
		return 86;
	}
	AimPoseTransition editedTransition;
	editedTransition.SetTarget(firstPose, 0.0, 2.0F);
	editedTransition.UpdateTarget(secondPose);
	if (editedTransition.Current(1.0) != AimPose{ -1.0F, 4.0F, 0.0F, -4.0F, 0.0F, 10.0F } ||
		editedTransition.Current(2.0) != secondPose) {
		return 91;
	}
	CameraOffsetOwnership offsetOwnership;
	RE::NiPoint3 offset{ 10.0F, 20.0F, 30.0F };
	offsetOwnership.Capture(offset);
	const AimPose offsetPose{ 2.0F, -4.0F, 6.0F };
	if (offsetOwnership.Update(offset, offsetPose, true, false) != CameraOffsetUpdate::kSuccess ||
		offset != RE::NiPoint3{ 12.0F, 16.0F, 36.0F }) {
		return 92;
	}
	offsetOwnership.Restore(offset);
	if (offset != RE::NiPoint3{ 10.0F, 20.0F, 30.0F }) {
		return 93;
	}
	offsetOwnership.Capture(offset);
	offsetOwnership.Update(offset, offsetPose, true, false);
	offset = { 8.0F, 8.0F, 8.0F };
	const AimPose changedOffsetPose{ 3.0F, 2.0F, 1.0F };
	if (offsetOwnership.Update(offset, changedOffsetPose, true, false) != CameraOffsetUpdate::kSuccess ||
		offset != RE::NiPoint3{ 11.0F, 10.0F, 9.0F }) {
		return 94;
	}
	offsetOwnership.Restore(offset);
	if (offset != RE::NiPoint3{ 8.0F, 8.0F, 8.0F }) {
		return 95;
	}
	offsetOwnership.Capture(offset);
	offsetOwnership.Update(offset, offsetPose, true, false);
	offset = { 5.0F, 5.0F, 5.0F };
	if (offsetOwnership.Update(offset, offsetPose, true, false) != CameraOffsetUpdate::kSuccess ||
		offset != RE::NiPoint3{ 5.0F, 5.0F, 5.0F } ||
		offsetOwnership.Update(offset, offsetPose, true, true) != CameraOffsetUpdate::kSuccess ||
		offset != RE::NiPoint3{ 7.0F, 1.0F, 11.0F }) {
		return 99;
	}
	offsetOwnership.Restore(offset);
	if (offset != RE::NiPoint3{ 5.0F, 5.0F, 5.0F }) {
		return 100;
	}
	offsetOwnership.Capture(offset);
	offsetOwnership.Update(offset, offsetPose, true, false);
	offset = { 7.0F, 7.0F, 7.0F };
	if (offsetOwnership.Update(offset, changedOffsetPose, false, false) != CameraOffsetUpdate::kOwnershipLost) {
		return 96;
	}
	offsetOwnership.Restore(offset);
	if (offset != RE::NiPoint3{ 7.0F, 7.0F, 7.0F }) {
		return 97;
	}
	offset = { std::numeric_limits<float>::max(), 0.0F, 0.0F };
	offsetOwnership.Capture(offset);
	Settings overflowSettings;
	overflowSettings.offsetX = std::numeric_limits<float>::max();
	if (offsetOwnership.CanApply(overflowSettings) ||
		offsetOwnership.Update(offset, AimPose{ overflowSettings.offsetX }, true, false) != CameraOffsetUpdate::kOverflow ||
		offset.x != std::numeric_limits<float>::max() || offsetOwnership.Adjusted()) {
		return 98;
	}
	const WeaponForProfile weapon{
		{ "Weapons.esp", 0x123 },
		{ { "Optics.esm", 0x456 }, { "Weapons.esp", 0x789 } }
	};
	const ProfileWeaponRule matching{
		{ "weapons.ESP", 0x123 },
		{ { "optics.esm", 0x456 }, { "WEAPONS.esp", 0x789 } }
	};
	auto missingAttachment = matching;
	missingAttachment.attachments.push_back({ "Optics.esm", 0x999 });
	const std::vector<ProfileCandidate> candidates{
		{ "Wildcard", { 0, 0, {} } },
		{ "Matched", { 0, 10, { matching } } },
		{ "Missing", { 0, 20, { missingAttachment } } },
		{ "Zulu", { 2, 5, { matching } } },
		{ "alpha", { 2, 5, { matching } } },
		{ "Other", { 1, 100, { { { "Weapons.esp", 0x124 }, {} } } } }
	};
	const auto winners = WinningProfileLayers(candidates, weapon);
	if (winners.size() != 2 || winners[0].name != "Matched" || winners[1].name != "alpha" ||
		MatchesProfileRules({ 0, 0, { missingAttachment } }, weapon) ||
		!MatchesProfileRules({ 0, 0, { missingAttachment, matching } }, weapon)) {
		return 40;
	}
	const std::vector<ProfileCandidate> tiedWeaponProfiles{
		{ "Alpha unmatched", { 0, 5, { missingAttachment } } },
		{ "Zulu matched", { 0, 5, { matching } } },
		{ "Aardvark wrong weapon", { 0, 20, { { { "Weapons.esp", 0x124 }, {} } } } }
	};
	const auto tiedWeaponWinners = WinningProfileLayers(tiedWeaponProfiles, weapon);
	if (tiedWeaponWinners.size() != 1 || tiedWeaponWinners.front().name != "Zulu matched") {
		return 72;
	}
	const std::vector<ProfileCandidate> armorCandidates{
		{ "General", { 0, 0, {} } },
		{ "Armor", { 0, 5, { matching }, true } },
		{ "Armor wildcard", { 1, 0, {}, true } }
	};
	auto armoredWeapon = weapon;
	armoredWeapon.inPowerArmor = true;
	const auto unarmoredWinners = WinningProfileLayers(armorCandidates, weapon);
	const auto armoredWinners = WinningProfileLayers(armorCandidates, armoredWeapon);
	if (SameWeaponSnapshot(weapon, armoredWeapon) || !SameWeaponSnapshot(weapon, weapon) ||
		unarmoredWinners.size() != 1 || unarmoredWinners[0].name != "General" ||
		armoredWinners.size() != 2 || armoredWinners[0].name != "Armor" ||
		armoredWinners[1].name != "Armor wildcard" ||
		SelectProfileUpdate(unarmoredWinners, "Armor", 0, true).name != "General" ||
		!WinningProfileLayers({ armorCandidates[1] }, weapon).empty()) {
		return 78;
	}
	auto armoredMissingAttachment = armoredWeapon;
	armoredMissingAttachment.attachments.clear();
	if (MatchesProfileRules(armorCandidates[1].rules, armoredMissingAttachment) ||
		!MatchesProfileRules(armorCandidates[0].rules, armoredWeapon)) {
		return 79;
	}
	ProfileZoomMemory zoomMemory;
	if (zoomMemory.Select("One", 2.0F, 1.0F, 6.0F, true) != 2.0F) {
		return 73;
	}
	if (zoomMemory.Select("One", 4.0F, 1.2F, 2.0F, false) != 1.2F ||
		zoomMemory.Select("One", 0.5F, 1.2F, 2.0F, false) != 1.2F ||
		zoomMemory.Select("One", 4.0F, 1.2F, 2.0F, true) != 1.2F ||
		zoomMemory.Select("One", 1.5F, 1.2F, 2.0F, false) != 1.5F) {
		return 77;
	}
	zoomMemory.Remember("One", 4.0F, true);
	zoomMemory.Remember("Two", 5.0F, true);
	zoomMemory.Remember("", 6.0F, true);
	zoomMemory.Remember("Disabled", 6.0F, false);
	if (zoomMemory.Select("one", 2.0F, 1.0F, 6.0F, true) != 4.0F ||
		zoomMemory.Select("One", 2.0F, 1.0F, 6.0F, false) != 2.0F ||
		zoomMemory.Select("One", 4.0F, 1.2F, 2.0F, false) != 1.2F ||
		zoomMemory.Select("Disabled", 2.0F, 1.0F, 6.0F, true) != 2.0F ||
		zoomMemory.Select("Two", 2.0F, 1.0F, 3.0F, true) != 3.0F ||
		zoomMemory.Select("Two", 2.0F, 1.0F, 6.0F, true) != 5.0F ||
		zoomMemory.Select("", 2.0F, 1.0F, 6.0F, true) != 2.0F) {
		return 74;
	}
	zoomMemory.Remember("ONE", 3.0F, true);
	zoomMemory.Forget("two");
	if (zoomMemory.Select("One", 2.0F, 1.0F, 6.0F, true) != 3.0F ||
		zoomMemory.Select("Two", 2.0F, 1.0F, 6.0F, true) != 2.0F) {
		return 75;
	}
	zoomMemory.Clear();
	if (zoomMemory.Select("One", 2.0F, 1.0F, 6.0F, true) != 2.0F) {
		return 76;
	}
	const auto noMatches = WinningProfileLayers({ { "Missing", { 0, 0, { missingAttachment } } } }, weapon);
	if (!noMatches.empty() || !NextWinningProfile(noMatches, "Previously active").empty()) {
		return 46;
	}
	const std::vector<ProfileCandidate> signedCandidates{
		{ "Positive", { 3, -5, {} } },
		{ "Low", { -2, -10, {} } },
		{ "High", { -2, -3, {} } },
		{ "Middle", { 0, 0, {} } }
	};
	const auto signedWinners = WinningProfileLayers(signedCandidates, {});
	if (signedWinners.size() != 3 || signedWinners[0].name != "High" ||
		signedWinners[1].name != "Middle" || signedWinners[2].name != "Positive" ||
		NextWinningProfile(signedWinners, "high") != "Middle" ||
		NextWinningProfile(signedWinners, "Positive") != "High" ||
		NextWinningProfile(signedWinners, "Unknown") != "High" ||
		!NextWinningProfile({}, "Unknown").empty()) {
		return 41;
	}
	if (MatchingProfileForLayer(signedWinners, 0) != "Middle" ||
		MatchingProfileForLayer(signedWinners, -1) != "High" ||
		!MatchingProfileForLayer({}, 0).empty()) {
		return 47;
	}
	if (SelectProfileUpdate(noMatches, "Previously active", 0, true).action != ProfileUpdateAction::kDefaults ||
		SelectProfileUpdate(noMatches, "", 0, true).action != ProfileUpdateAction::kDefaults ||
		SelectProfileUpdate(noMatches, "", 0, false).action != ProfileUpdateAction::kNone ||
		SelectProfileUpdate(signedWinners, "middle", 0, true).action != ProfileUpdateAction::kNone) {
		return 54;
	}
	const auto selectedUpdate = SelectProfileUpdate(signedWinners, "Previous", 0, true);
	if (selectedUpdate.action != ProfileUpdateAction::kActivate || selectedUpdate.name != "Middle") {
		return 55;
	}
	const std::vector<ProfileCandidate> switchingCandidates{
		{ "General", { 0, 0, {} } },
		{ "Scoped", { 0, 1, { matching } } },
		{ "Alternate", { 2, 0, { matching } } }
	};
	const auto scopedWinners = WinningProfileLayers(switchingCandidates, weapon);
	auto unscopedWeapon = weapon;
	unscopedWeapon.attachments.clear();
	const auto unscopedWinners = WinningProfileLayers(switchingCandidates, unscopedWeapon);
	if (MatchingProfileForLayer(scopedWinners, 0) != "Scoped" ||
		MatchingProfileForLayer(scopedWinners, 2) != "Alternate" ||
		MatchingProfileForLayer(unscopedWinners, 2) != "General" ||
		NextWinningProfile(scopedWinners, "Scoped") != "Alternate") {
		return 53;
	}
	FineZoom3::Settings settings;
	float minimum = 0.0F;
	float maximum = 0.0F;
	Settings equalLimits;
	equalLimits.minZoomRatio = std::nextafter(1.3F, 2.0F);
	equalLimits.maxZoomRatio = 1.3F;
	PluginUI::NormalizeEditedZoomLimits(equalLimits.minZoomRatio, equalLimits.maxZoomRatio, true);
	if (equalLimits.minZoomRatio != 1.3F || !ValidSettings(equalLimits) ||
		!CalculateZoomBounds(2.0F, equalLimits, minimum, maximum) || minimum != maximum) {
		return 87;
	}
	equalLimits.maxZoomRatio = std::nextafter(1.3F, 0.0F);
	PluginUI::NormalizeEditedZoomLimits(equalLimits.minZoomRatio, equalLimits.maxZoomRatio, false);
	equalLimits.absoluteZoomLimits = true;
	std::stringstream equalLimitsJson;
	WriteSettings(equalLimitsJson, equalLimits);
	Settings loadedEqualLimits;
	if (equalLimits.maxZoomRatio != equalLimits.minZoomRatio ||
		!ReadSettings(equalLimitsJson, loadedEqualLimits) ||
		!CalculateZoomBounds(2.0F, loadedEqualLimits, minimum, maximum) ||
		minimum != 1.3F || maximum != minimum) {
		return 88;
	}
	equalLimits.minZoomRatio = 1.301F;
	equalLimits.maxZoomRatio = 1.3F;
	PluginUI::NormalizeEditedZoomLimits(equalLimits.minZoomRatio, equalLimits.maxZoomRatio, true);
	if (ValidSettings(equalLimits)) {
		return 89;
	}
	if (!FineZoom3::CalculateZoomBounds(1.5F, settings, minimum, maximum) ||
		minimum != 1.5F || maximum != 1.5F) {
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
	settings.rememberZoomLevel = true;
	settings.layer = -3;
	settings.priority = -7;
	std::stringstream saved;
	FineZoom3::WriteSettings(saved, settings);
	FineZoom3::Settings loaded;
	if (!FineZoom3::ReadSettings(saved, loaded) ||
		loaded.zoomStep != settings.zoomStep || loaded.minZoomRatio != settings.minZoomRatio ||
		loaded.maxZoomRatio != settings.maxZoomRatio || loaded.offsetX != settings.offsetX ||
		loaded.offsetY != settings.offsetY || loaded.offsetZ != settings.offsetZ ||
		loaded.yaw != settings.yaw || loaded.pitch != settings.pitch || loaded.roll != settings.roll ||
		loaded.staticOptics != settings.staticOptics || loaded.absoluteZoomLimits != settings.absoluteZoomLimits ||
		loaded.seeThroughScopes != settings.seeThroughScopes || loaded.rememberZoomLevel != settings.rememberZoomLevel ||
		loaded.layer != settings.layer ||
		loaded.priority != settings.priority) {
		return 9;
	}
	const std::string legacyJson =
		"{\"zoomStep\":0.5,\"minZoomRatio\":1,\"maxZoomRatio\":4,"
		"\"offsetX\":0,\"offsetY\":0,\"offsetZ\":0,\"yaw\":0,\"pitch\":0,\"roll\":0}";
	std::istringstream legacy(legacyJson);
	if (!FineZoom3::ReadSettings(legacy, loaded) || loaded.maxZoomRatio != 4.0F ||
		!loaded.staticOptics || loaded.absoluteZoomLimits ||
		!loaded.seeThroughScopes || loaded.rememberZoomLevel || loaded.powerArmorOnly ||
		loaded.layer != 0 || loaded.priority != 0 || !loaded.weaponRules.empty()) {
		return 31;
	}
	const std::string fields = legacyJson.substr(1);
	Settings armorSettings;
	armorSettings.powerArmorOnly = true;
	std::stringstream armorSaved;
	WriteSettings(armorSaved, armorSettings);
	Settings armorRestored;
	if (!ReadSettings(armorSaved, armorRestored) || !armorRestored.powerArmorOnly) {
		return 80;
	}
	std::istringstream invalidArmor("{\"powerArmorOnly\":0," + fields);
	std::istringstream duplicateArmor("{\"powerArmorOnly\":true,\"powerArmorOnly\":false," + fields);
	if (ReadSettings(invalidArmor, armorRestored) || ReadSettings(duplicateArmor, armorRestored)) {
		return 81;
	}
	Settings withRules;
	withRules.weaponRules = { matching, { { "Another.esl", 0xABC }, {} } };
	std::stringstream savedRules;
	WriteSettings(savedRules, withRules);
	Settings restoredRules;
	if (savedRules.str().find("\"localId\": \"0x000123\"") == std::string::npos ||
		savedRules.str().find("\"localId\": \"0x000456\"") == std::string::npos ||
		savedRules.str().find("\"localId\": \"0x000ABC\"") == std::string::npos ||
		!ReadSettings(savedRules, restoredRules) || restoredRules.weaponRules.size() != 2 ||
		!SameProfileForm(restoredRules.weaponRules[0].weapon, matching.weapon) ||
		restoredRules.weaponRules[0].attachments.size() != 2 ||
		!SameProfileForm(restoredRules.weaponRules[0].attachments[1], matching.attachments[1]) ||
		!restoredRules.weaponRules[1].attachments.empty()) {
		return 48;
	}
	std::istringstream reorderedRules(
		"{\"weaponRules\":[{\"attachments\":[{\"localId\":\"0x456\",\"plugin\":\"Optics.esm\"}],"
		"\"weapon\":{\"localId\":\"0x123\",\"plugin\":\"Weapons.esp\"}}]," + fields);
	if (!ReadSettings(reorderedRules, restoredRules) || restoredRules.weaponRules.size() != 1 ||
		!MatchesProfileRules({ 0, 0, restoredRules.weaponRules }, weapon)) {
		return 49;
	}
	std::istringstream mixedCaseHex(
		"{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\",\"localId\":\"0X0000aBcD\"},"
		"\"attachments\":[]}]," + fields);
	if (!ReadSettings(mixedCaseHex, restoredRules) || restoredRules.weaponRules[0].weapon.localId != 0xABCD) {
		return 57;
	}
	const std::vector<std::string> invalidHexIds{
		"0x", "123", "0x12G4", "0x1000000", "0x100000000", "0x-1"
	};
	for (const auto& id : invalidHexIds) {
		std::istringstream invalidHex("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
			"\"localId\":\"" + id + "\"},\"attachments\":[]}]," + fields);
		if (ReadSettings(invalidHex, restoredRules)) {
			return 58;
		}
	}
	std::istringstream decimalWeapon("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
		"\"localId\":291},\"attachments\":[]}]," + fields);
	std::istringstream decimalAttachment("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
		"\"localId\":\"0x123\"},\"attachments\":[{\"plugin\":\"Optics.esm\",\"localId\":1110}]}]," + fields);
	if (ReadSettings(decimalWeapon, restoredRules) || ReadSettings(decimalAttachment, restoredRules)) {
		return 59;
	}
	std::istringstream invalidRule("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"bad/name.esp\","
		"\"localId\":\"0x1\"},\"attachments\":[]}]," + fields);
	std::istringstream invalidId("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
		"\"localId\":\"0x1000000\"},\"attachments\":[]}]," + fields);
	std::istringstream missingRuleField("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
		"\"localId\":\"0x1\"}}]," + fields);
	std::istringstream trailingRuleComma("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
		"\"localId\":\"0x1\"},\"attachments\":[]},]," + fields);
	if (ReadSettings(invalidRule, restoredRules) || ReadSettings(invalidId, restoredRules) ||
		ReadSettings(missingRuleField, restoredRules) || ReadSettings(trailingRuleComma, restoredRules)) {
		return 50;
	}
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
	std::istringstream invalidRemember("{\"rememberZoomLevel\":0," + fields);
	std::istringstream duplicateRemember("{\"rememberZoomLevel\":true,\"rememberZoomLevel\":false," + fields);
	std::istringstream invalidLayer("{\"layer\":1.5," + fields);
	std::istringstream duplicateLayer("{\"layer\":-1,\"layer\":-2," + fields);
	std::istringstream duplicatePriority("{\"priority\":1,\"priority\":2," + fields);
	std::istringstream trailingComma(legacyJson.substr(0, legacyJson.size() - 1) + ",}");
	if (FineZoom3::ReadSettings(invalidFlag, loaded) || FineZoom3::ReadSettings(duplicateFlag, loaded) ||
		FineZoom3::ReadSettings(invalidAbsolute, loaded) || FineZoom3::ReadSettings(duplicateAbsolute, loaded) ||
		FineZoom3::ReadSettings(invalidSts, loaded) || FineZoom3::ReadSettings(duplicateSts, loaded) ||
		FineZoom3::ReadSettings(invalidRemember, loaded) || FineZoom3::ReadSettings(duplicateRemember, loaded) ||
		FineZoom3::ReadSettings(invalidLayer, loaded) || FineZoom3::ReadSettings(duplicateLayer, loaded) ||
		FineZoom3::ReadSettings(duplicatePriority, loaded) ||
		FineZoom3::ReadSettings(trailingComma, loaded)) {
		return 33;
	}
	std::istringstream signedExtremes("{\"layer\":-2147483648,\"priority\":-2147483648," + fields);
	if (!FineZoom3::ReadSettings(signedExtremes, loaded) ||
		loaded.layer != std::numeric_limits<int>::min() || loaded.priority != std::numeric_limits<int>::min()) {
		return 42;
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
	if (FineZoom3::ProfileDisplayName("Master settings") != "Master settings" ||
		FineZoom3::ProfileDisplayName("Default") != "Default") {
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
	const FineZoom3::Settings defaults;
	if (!FineZoom3::GetActiveProfile().empty() || !FineZoom3::ListProfiles().empty() ||
		FineZoom3::GetSettings().yaw != defaults.yaw ||
		FineZoom3::GetSettings().zoomStep != defaults.zoomStep ||
		!FineZoom3::GetSettings().seeThroughScopes) {
		return 15;
	}
	if (!FineZoom3::CreateProfile("Master settings", defaults) ||
		!FineZoom3::CreateProfile("Default", defaults) ||
		!FineZoom3::ActivateProfile("Master settings", defaults)) {
		return 16;
	}
	FineZoom3::LoadSettings();
	if (FineZoom3::GetActiveProfile() != "Default" ||
		!FineZoom3::DeleteProfile("Master settings") || !FineZoom3::DeleteProfile("Default") ||
		!FineZoom3::ActivateProfile("", defaults)) {
		return 45;
	}
	if (!defaults.staticOptics || defaults.absoluteZoomLimits || !defaults.seeThroughScopes || defaults.rememberZoomLevel ||
		!FineZoom3::CreateProfile("Profile 1", defaults) ||
		FineZoom3::CreateProfile("profile 1", defaults) ||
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
		!FineZoom3::GetSettings().rememberZoomLevel) {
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
	Settings duplicate;
	if (FineZoom3::GetActiveProfile() != "Profile 1" || !FineZoom3::LoadProfile("Profile 2", duplicate) ||
		duplicate.pitch != 84.0F ||
		duplicate.zoomStep != edited.zoomStep || duplicate.minZoomRatio != edited.minZoomRatio ||
		duplicate.maxZoomRatio != edited.maxZoomRatio || duplicate.offsetX != edited.offsetX ||
		duplicate.offsetY != edited.offsetY || duplicate.offsetZ != edited.offsetZ ||
		duplicate.yaw != edited.yaw || duplicate.roll != edited.roll || duplicate.staticOptics != edited.staticOptics ||
		duplicate.absoluteZoomLimits != edited.absoluteZoomLimits || duplicate.seeThroughScopes != edited.seeThroughScopes ||
		duplicate.rememberZoomLevel != edited.rememberZoomLevel ||
		!FineZoom3::LoadProfile("Profile 1", loaded) || loaded.pitch != 42.0F) {
		return 28;
	}
	if (!FineZoom3::CreateProfile("Default", edited)) {
		return 29;
	}
	if (!FineZoom3::LoadProfile("Default", loaded) || loaded.pitch != 84.0F ||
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
	if (FineZoom3::GetActiveProfile() != "Profile 1" || FineZoom3::GetSettings().pitch != 42.0F) {
		return 24;
	}
	if (!FineZoom3::ActivateProfile("Master settings", defaults)) {
		return 20;
	}
	FineZoom3::LoadSettings();
	if (FineZoom3::GetActiveProfile() != "Profile 1" ||
		!FineZoom3::LoadProfile("Profile 1", loaded) || loaded.pitch != 42.0F) {
		return 21;
	}
	if (!FineZoom3::DeleteProfile("Profile 1") || !FineZoom3::DeleteProfile("Profile 2") ||
		!FineZoom3::ListProfiles().empty() || !FineZoom3::ActivateProfile("", defaults)) {
		return 22;
	}
	FineZoom3::LoadSettings();
	if (!FineZoom3::GetActiveProfile().empty() || FineZoom3::GetSettings().pitch != defaults.pitch) {
		return 43;
	}
	withRules.yaw = 23.0F;
	if (!FineZoom3::CreateProfile("Rules", withRules) || !FineZoom3::LoadProfile("Rules", restoredRules) ||
		restoredRules.weaponRules.size() != 2 ||
		!SameProfileForm(restoredRules.weaponRules[0].weapon, matching.weapon)) {
		return 51;
	}
	if (!ActivateProfile("Rules", restoredRules) || GetSettings().yaw != 23.0F ||
		SelectProfileUpdate(noMatches, GetActiveProfile(), GetSettings().layer, true).action != ProfileUpdateAction::kDefaults ||
		!ActivateProfile("", Settings{}) || !GetActiveProfile().empty() ||
		GetSettings().yaw != defaults.yaw || !GetSettings().weaponRules.empty() ||
		!LoadProfile("Rules", restoredRules) || restoredRules.yaw != 23.0F) {
		return 56;
	}
	FineZoom3::LoadSettings();
	if (!FineZoom3::GetActiveProfile().empty() || !FineZoom3::DeleteProfile("Rules")) {
		return 52;
	}
	Settings cached = defaults;
	cached.pitch = 11.0F;
	if (!CreateProfile("Cache", cached) || !LoadProfile("Cache", loaded) || loaded.pitch != 11.0F) {
		return 57;
	}
	cached.pitch = 22.0F;
	if (!SaveProfile("Cache", cached) || !LoadProfile("Cache", loaded) || loaded.pitch != 22.0F ||
		CreateProfile("cache", defaults)) {
		return 58;
	}
	auto invalidSettings = cached;
	invalidSettings.pitch = 181.0F;
	if (SaveProfile("Cache", invalidSettings) || !LoadProfile("Cache", loaded) || loaded.pitch != 22.0F) {
		return 65;
	}
	const auto cachePath = directory.path / "refined_zoom" / "Cache.json";
	const auto externalPath = directory.path / "refined_zoom" / "External.json";
	cached.pitch = 33.0F;
	{
		std::ofstream externalEdit(cachePath);
		WriteSettings(externalEdit, cached);
		std::ofstream externalProfile(externalPath);
		WriteSettings(externalProfile, defaults);
	}
	if (!LoadProfile("Cache", loaded) || loaded.pitch != 22.0F ||
		ListProfiles().size() != 1 || LoadProfile("External", loaded)) {
		return 59;
	}
	LoadSettings();
	if (!ProfileCacheReady() || !LoadProfile("Cache", loaded) || loaded.pitch != 33.0F ||
		ListProfiles().size() != 2 || !LoadProfile("External", loaded)) {
		return 60;
	}
	SetSettings(cached);
	{
		std::ofstream invalid(cachePath);
		invalid << "invalid json";
	}
	LoadSettings();
	if (ProfileCacheReady() || GetSettings().pitch != 33.0F ||
		LoadProfile("External", loaded) || ListProfiles().size() != 2) {
		return 61;
	}
	{
		std::ofstream repaired(cachePath);
		WriteSettings(repaired, cached);
	}
	LoadSettings();
	if (!ProfileCacheReady() || !LoadProfile("Cache", loaded) || loaded.pitch != 33.0F) {
		return 62;
	}
	std::filesystem::remove(cachePath, error);
	if (error || DeleteProfile("Cache") || !LoadProfile("Cache", loaded) || loaded.pitch != 33.0F) {
		return 63;
	}
	{
		std::ofstream restored(cachePath);
		WriteSettings(restored, cached);
	}
	if (!DeleteProfile("Cache") || !DeleteProfile("External") || !ListProfiles().empty()) {
		return 64;
	}
	const auto globalPath = directory.path / "refined_zoom.json";
	{
		std::ofstream global(globalPath);
		global << "{\"debugLogging\":true}\n";
	}
	LoadSettings();
	if (!ProfileCacheReady() || spdlog::get_level() != spdlog::level::debug ||
		!CreateProfile("Debug", defaults) || !ActivateProfile("Debug", defaults)) {
		return 66;
	}
	if (!SetDebugLogging(false) || DebugLoggingEnabled() || spdlog::get_level() != spdlog::level::info ||
		!SetDebugLogging(true) || !DebugLoggingEnabled() || spdlog::get_level() != spdlog::level::debug) {
		return 72;
	}
	{
		std::ifstream global(globalPath);
		std::stringstream contents;
		contents << global.rdbuf();
		if (contents.str().find("\"debugLogging\": true") == std::string::npos ||
			contents.str().find("activeProfile") != std::string::npos) {
			return 67;
		}
	}
	LoadSettings();
	if (GetActiveProfile() != "Debug" || spdlog::get_level() != spdlog::level::debug ||
		!ActivateProfile("", defaults) || !DeleteProfile("Debug")) {
		return 71;
	}
	{
		std::ofstream global(globalPath);
		global << "{\"debugLogging\":\"yes\"}\n";
	}
	LoadSettings();
	if (ProfileCacheReady() || ActivateProfile("", defaults)) {
		return 68;
	}
	{
		std::ifstream global(globalPath);
		std::stringstream contents;
		contents << global.rdbuf();
		if (contents.str().find("\"yes\"") == std::string::npos) {
			return 69;
		}
	}
	{
		std::ofstream global(globalPath);
		global << "{\"debugLogging\":false}\n";
	}
	LoadSettings();
	if (!ProfileCacheReady() || spdlog::get_level() != spdlog::level::info) {
		return 70;
	}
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
	if (!concurrentSuccess || !ReadDebugLogging(persistedGlobal, persistedDebug) ||
		persistedDebug != DebugLoggingEnabled() ||
		spdlog::get_level() != (persistedDebug ? spdlog::level::debug : spdlog::level::info)) {
		return 90;
	}
	return 0;
}
