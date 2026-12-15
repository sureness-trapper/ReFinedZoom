#include "TestSupport.h"

#include "../src/CameraOffset.h"
#include "../src/PluginUI.h"
#include "../src/ProfileRules.h"
#include "../src/Settings.h"
#include "../src/SettingsIO.h"
#include "../src/ZoomController.h"

#include <cmath>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace SettingsTests
{
	bool PoseAndCameraOffset()
	{
		using namespace ReFinedZoom;
		TEST_REQUIRE_FALSE(AimTransitionFraction(0.0F, 2.0F) != 0.0F ||
			AimTransitionFraction(1.0F, 2.0F) != 0.5F ||
			AimTransitionFraction(2.0F, 2.0F) != 1.0F ||
			AimTransitionFraction(3.0F, 2.0F) != 1.0F ||
			AimTransitionFraction(-1.0F, 2.0F) != 0.0F ||
			AimTransitionFraction(0.0F, 0.0F) != 1.0F ||
			AimTransitionFraction(0.0F, -1.0F) != 1.0F ||
			AimTransitionFraction(0.0F, std::numeric_limits<float>::quiet_NaN()) != 1.0F);
		AimPoseTransition poseTransition;
		const AimPose firstPose{ 2.0F, 4.0F, 6.0F, 8.0F, 10.0F, 12.0F };
		const AimPose secondPose{ -2.0F, 8.0F, 0.0F, -8.0F, 0.0F, 20.0F };
		poseTransition.SetTarget(firstPose, 0.0, 2.0F);
		TEST_REQUIRE_FALSE(poseTransition.Current(0.0) != AimPose{} ||
			poseTransition.Current(1.0) != AimPose{ 1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F });
		poseTransition.SetTarget(secondPose, 1.0, 2.0F);
		TEST_REQUIRE_FALSE(poseTransition.Current(1.0) != AimPose{ 1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F } ||
			poseTransition.Current(2.0) != AimPose{ -0.5F, 5.0F, 1.5F, -2.0F, 2.5F, 13.0F });
		poseTransition.SetTarget({}, 2.0, 2.0F);
		const AimPose halfwayOut{ -0.25F, 2.5F, 0.75F, -1.0F, 1.25F, 6.5F };
		TEST_REQUIRE_FALSE(poseTransition.Current(3.0) != halfwayOut || poseTransition.Finished(3.0));
		poseTransition.SetTarget(firstPose, 3.0, 2.0F);
		TEST_REQUIRE_FALSE(poseTransition.Current(3.0) != halfwayOut ||
			poseTransition.Current(5.0) != firstPose || !poseTransition.Finished(5.0));
		poseTransition.SetTarget({}, 5.0, 2.0F);
		TEST_REQUIRE_FALSE(poseTransition.Current(7.0) != AimPose{} || !poseTransition.Finished(7.0));
		poseTransition.SetTarget(firstPose, 7.0, 0.0F);
		TEST_REQUIRE_FALSE(poseTransition.Current(7.0) != firstPose || !poseTransition.Finished(7.0));
		AimPoseTransition editedTransition;
		editedTransition.SetTarget(firstPose, 0.0, 2.0F);
		editedTransition.UpdateTarget(secondPose);
		TEST_REQUIRE_FALSE(editedTransition.Current(1.0) != AimPose{ -1.0F, 4.0F, 0.0F, -4.0F, 0.0F, 10.0F } ||
			editedTransition.Current(2.0) != secondPose);
		CameraOffsetOwnership offsetOwnership;
		RE::NiPoint3 offset{ 10.0F, 20.0F, 30.0F };
		offsetOwnership.Capture(offset);
		const AimPose offsetPose{ 2.0F, -4.0F, 6.0F };
		TEST_REQUIRE_FALSE(offsetOwnership.Update(offset, offsetPose, true, false) != CameraOffsetUpdate::kSuccess ||
			offset != RE::NiPoint3{ 12.0F, 16.0F, 36.0F });
		offsetOwnership.Restore(offset);
		TEST_REQUIRE_FALSE(offset != RE::NiPoint3{ 10.0F, 20.0F, 30.0F });
		// Absolute mode replaces the captured offset instead of adding to it,
		// and restore still returns to the captured original.
		offsetOwnership.Capture(offset);
		TEST_REQUIRE_FALSE(offsetOwnership.Update(offset, offsetPose, true, false, true) != CameraOffsetUpdate::kSuccess ||
			offset != RE::NiPoint3{ 2.0F, -4.0F, 6.0F });
		offsetOwnership.Restore(offset);
		TEST_REQUIRE_FALSE(offset != RE::NiPoint3{ 10.0F, 20.0F, 30.0F });
		offsetOwnership.Capture(offset);
		offsetOwnership.Update(offset, offsetPose, true, false);
		offset = { 8.0F, 8.0F, 8.0F };
		const AimPose changedOffsetPose{ 3.0F, 2.0F, 1.0F };
		TEST_REQUIRE_FALSE(offsetOwnership.Update(offset, changedOffsetPose, true, false) != CameraOffsetUpdate::kSuccess ||
			offset != RE::NiPoint3{ 11.0F, 10.0F, 9.0F });
		offsetOwnership.Restore(offset);
		TEST_REQUIRE_FALSE(offset != RE::NiPoint3{ 8.0F, 8.0F, 8.0F });
		offsetOwnership.Capture(offset);
		offsetOwnership.Update(offset, offsetPose, true, false);
		offset = { 5.0F, 5.0F, 5.0F };
		TEST_REQUIRE_FALSE(offsetOwnership.Update(offset, offsetPose, true, false) != CameraOffsetUpdate::kSuccess ||
			offset != RE::NiPoint3{ 5.0F, 5.0F, 5.0F } ||
			offsetOwnership.Update(offset, offsetPose, true, true) != CameraOffsetUpdate::kSuccess ||
			offset != RE::NiPoint3{ 7.0F, 1.0F, 11.0F });
		offsetOwnership.Restore(offset);
		TEST_REQUIRE_FALSE(offset != RE::NiPoint3{ 5.0F, 5.0F, 5.0F });
		offsetOwnership.Capture(offset);
		offsetOwnership.Update(offset, offsetPose, true, false);
		offset = { 7.0F, 7.0F, 7.0F };
		TEST_REQUIRE_FALSE(offsetOwnership.Update(offset, changedOffsetPose, false, false) != CameraOffsetUpdate::kOwnershipLost);
		offsetOwnership.Restore(offset);
		TEST_REQUIRE_FALSE(offset != RE::NiPoint3{ 7.0F, 7.0F, 7.0F });
		offset = { std::numeric_limits<float>::max(), 0.0F, 0.0F };
		offsetOwnership.Capture(offset);
		Settings overflowSettings;
		overflowSettings.offsetX = std::numeric_limits<float>::max();
		TEST_REQUIRE_FALSE(offsetOwnership.CanApply(overflowSettings) ||
			offsetOwnership.Update(offset, AimPose{ overflowSettings.offsetX }, true, false) != CameraOffsetUpdate::kOverflow ||
			offset.x != std::numeric_limits<float>::max() || offsetOwnership.Adjusted());
		return true;
	}

	bool ProfileRules()
	{
		using namespace ReFinedZoom;
		const WeaponForProfile weapon{
			{ "Weapons.esp", 0x123 },
			{ { "Optics.esm", 0x456 }, { "Weapons.esp", 0x789 } },
			false,
			{ "VATSEnabled", "CanBurn" }
		};
		const ProfileWeaponRule matching{
			{ "weapons.ESP", 0x123 },
			{ { "optics.esm", 0x456 }, { "WEAPONS.esp", 0x789 } },
			{ "vatsenabled" }
		};
		auto missingAttachment = matching;
		missingAttachment.attachments.push_back({ "Optics.esm", 0x999 });
		auto missingKeyword = matching;
		missingKeyword.keywords.push_back("IgnoreRespiration");
		const std::vector<ProfileCandidate> candidates{
			{ "Wildcard", { 0, 0, {} } },
			{ "Matched", { 0, 10, { matching } } },
			{ "Missing", { 0, 20, { missingAttachment } } },
			{ "Zulu", { 2, 5, { matching } } },
			{ "alpha", { 2, 5, { matching } } },
			{ "Other", { 1, 100, { { { "Weapons.esp", 0x124 }, {} } } } }
		};
		const auto winners = WinningProfileLayers(candidates, weapon);
		TEST_REQUIRE_FALSE(winners.size() != 2 || winners[0].name != "Matched" || winners[1].name != "alpha" ||
			MatchesProfileRules({ 0, 0, { missingAttachment } }, weapon) ||
			!MatchesProfileRules({ 0, 0, { missingAttachment, matching } }, weapon));
		auto noKeywords = matching;
		noKeywords.keywords.clear();
		TEST_REQUIRE_FALSE(MatchesProfileRules({ 0, 0, { missingKeyword } }, weapon) ||
			!MatchesProfileRules({ 0, 0, { noKeywords } }, weapon));
		auto anyWeapon = matching;
		anyWeapon.weapon = ProfileForm{};
		auto anyWeaponMissingAttachment = anyWeapon;
		anyWeaponMissingAttachment.attachments.clear();
		anyWeaponMissingAttachment.attachments.push_back({ "Optics.esm", 0x999 });
		TEST_REQUIRE_FALSE(!MatchesProfileRules({ 0, 0, { anyWeapon } }, weapon) ||
			MatchesProfileRules({ 0, 0, { anyWeaponMissingAttachment } }, weapon));
		const std::vector<ProfileCandidate> tiedWeaponProfiles{
			{ "Alpha unmatched", { 0, 5, { missingAttachment } } },
			{ "Zulu matched", { 0, 5, { matching } } },
			{ "Aardvark wrong weapon", { 0, 20, { { { "Weapons.esp", 0x124 }, {} } } } }
		};
		const auto tiedWeaponWinners = WinningProfileLayers(tiedWeaponProfiles, weapon);
		TEST_REQUIRE_FALSE(tiedWeaponWinners.size() != 1 || tiedWeaponWinners.front().name != "Zulu matched");
		const std::vector<ProfileCandidate> armorCandidates{
			{ "General", { 0, 0, {} } },
			{ "Armor", { 0, 5, { matching }, true } },
			{ "Armor wildcard", { 1, 0, {}, true } }
		};
		auto armoredWeapon = weapon;
		armoredWeapon.inPowerArmor = true;
		const auto unarmoredWinners = WinningProfileLayers(armorCandidates, weapon);
		const auto armoredWinners = WinningProfileLayers(armorCandidates, armoredWeapon);
		TEST_REQUIRE_FALSE(SameWeaponSnapshot(weapon, armoredWeapon) || !SameWeaponSnapshot(weapon, weapon) ||
			unarmoredWinners.size() != 1 || unarmoredWinners[0].name != "General" ||
			armoredWinners.size() != 2 || armoredWinners[0].name != "Armor" ||
			armoredWinners[1].name != "Armor wildcard" ||
			SelectProfileUpdate(unarmoredWinners, "Armor", 0, true).name != "General" ||
			!WinningProfileLayers({ armorCandidates[1] }, weapon).empty());
		auto armoredMissingAttachment = armoredWeapon;
		armoredMissingAttachment.attachments.clear();
		TEST_REQUIRE_FALSE(MatchesProfileRules(armorCandidates[1].rules, armoredMissingAttachment) ||
			!MatchesProfileRules(armorCandidates[0].rules, armoredWeapon));
		ProfileZoomMemory zoomMemory;
		TEST_REQUIRE_FALSE(zoomMemory.Select("One", 2.0F, 1.0F, 6.0F, true) != 2.0F);
		TEST_REQUIRE_FALSE(zoomMemory.Select("One", 4.0F, 1.2F, 2.0F, false) != 1.2F ||
			zoomMemory.Select("One", 0.5F, 1.2F, 2.0F, false) != 1.2F ||
			zoomMemory.Select("One", 4.0F, 1.2F, 2.0F, true) != 1.2F ||
			zoomMemory.Select("One", 1.5F, 1.2F, 2.0F, false) != 1.5F);
		zoomMemory.Remember("One", 4.0F, true);
		zoomMemory.Remember("Two", 5.0F, true);
		zoomMemory.Remember("", 6.0F, true);
		zoomMemory.Remember("Disabled", 6.0F, false);
		TEST_REQUIRE_FALSE(zoomMemory.Select("one", 2.0F, 1.0F, 6.0F, true) != 4.0F ||
			zoomMemory.Select("One", 2.0F, 1.0F, 6.0F, false) != 2.0F ||
			zoomMemory.Select("One", 4.0F, 1.2F, 2.0F, false) != 1.2F ||
			zoomMemory.Select("Disabled", 2.0F, 1.0F, 6.0F, true) != 2.0F ||
			zoomMemory.Select("Two", 2.0F, 1.0F, 3.0F, true) != 3.0F ||
			zoomMemory.Select("Two", 2.0F, 1.0F, 6.0F, true) != 5.0F ||
			zoomMemory.Select("", 2.0F, 1.0F, 6.0F, true) != 2.0F);
		zoomMemory.Remember("ONE", 3.0F, true);
		zoomMemory.Forget("two");
		TEST_REQUIRE_FALSE(zoomMemory.Select("One", 2.0F, 1.0F, 6.0F, true) != 3.0F ||
			zoomMemory.Select("Two", 2.0F, 1.0F, 6.0F, true) != 2.0F);
		zoomMemory.Clear();
		TEST_REQUIRE_FALSE(zoomMemory.Select("One", 2.0F, 1.0F, 6.0F, true) != 2.0F);
		const auto noMatches = WinningProfileLayers({ { "Missing", { 0, 0, { missingAttachment } } } }, weapon);
		TEST_REQUIRE_FALSE(!noMatches.empty() || !NextWinningProfile(noMatches, "Previously active").empty());
		const std::vector<ProfileCandidate> signedCandidates{
			{ "Positive", { 3, -5, {} } },
			{ "Low", { -2, -10, {} } },
			{ "High", { -2, -3, {} } },
			{ "Middle", { 0, 0, {} } }
		};
		const auto signedWinners = WinningProfileLayers(signedCandidates, {});
		TEST_REQUIRE_FALSE(signedWinners.size() != 3 || signedWinners[0].name != "High" ||
			signedWinners[1].name != "Middle" || signedWinners[2].name != "Positive" ||
			NextWinningProfile(signedWinners, "high") != "Middle" ||
			NextWinningProfile(signedWinners, "Positive") != "High" ||
			NextWinningProfile(signedWinners, "Unknown") != "High" ||
			!NextWinningProfile({}, "Unknown").empty());
		TEST_REQUIRE_FALSE(MatchingProfileForLayer(signedWinners, 0) != "Middle" ||
			MatchingProfileForLayer(signedWinners, -1) != "High" ||
			!MatchingProfileForLayer({}, 0).empty());
		TEST_REQUIRE_FALSE(SelectProfileUpdate(noMatches, "Previously active", 0, true).action != ProfileUpdateAction::kDefaults ||
			SelectProfileUpdate(noMatches, "", 0, true).action != ProfileUpdateAction::kDefaults ||
			SelectProfileUpdate(noMatches, "", 0, false).action != ProfileUpdateAction::kNone ||
			SelectProfileUpdate(signedWinners, "middle", 0, true).action != ProfileUpdateAction::kNone);
		const auto selectedUpdate = SelectProfileUpdate(signedWinners, "Previous", 0, true);
		TEST_REQUIRE_FALSE(selectedUpdate.action != ProfileUpdateAction::kActivate || selectedUpdate.name != "Middle");
		const std::vector<ProfileCandidate> switchingCandidates{
			{ "General", { 0, 0, {} } },
			{ "Scoped", { 0, 1, { matching } } },
			{ "Alternate", { 2, 0, { matching } } }
		};
		const auto scopedWinners = WinningProfileLayers(switchingCandidates, weapon);
		auto unscopedWeapon = weapon;
		unscopedWeapon.attachments.clear();
		const auto unscopedWinners = WinningProfileLayers(switchingCandidates, unscopedWeapon);
		TEST_REQUIRE_FALSE(MatchingProfileForLayer(scopedWinners, 0) != "Scoped" ||
			MatchingProfileForLayer(scopedWinners, 2) != "Alternate" ||
			MatchingProfileForLayer(unscopedWinners, 2) != "General" ||
			NextWinningProfile(scopedWinners, "Scoped") != "Alternate");
		return true;
	}

	bool SettingsIO()
	{
		using namespace ReFinedZoom;
		WeaponForProfile weapon{
			{ "Weapons.esp", 0x123 },
			{ { "Optics.esm", 0x456 }, { "Weapons.esp", 0x789 } }
		};
		ProfileWeaponRule matching{
			{ "weapons.ESP", 0x123 },
			{ { "optics.esm", 0x456 }, { "WEAPONS.esp", 0x789 } }
		};
		ReFinedZoom::Settings settings;
		float minimum = 0.0F;
		float maximum = 0.0F;
		Settings equalLimits;
		equalLimits.minZoomRatio = std::nextafter(1.3F, 2.0F);
		equalLimits.maxZoomRatio = 1.3F;
		PluginUI::NormalizeEditedZoomLimits(equalLimits.minZoomRatio, equalLimits.maxZoomRatio, true);
		TEST_REQUIRE_FALSE(equalLimits.minZoomRatio != 1.3F || !ValidSettings(equalLimits) ||
			!CalculateZoomBounds(2.0F, equalLimits, minimum, maximum) || minimum != maximum);
		equalLimits.maxZoomRatio = std::nextafter(1.3F, 0.0F);
		PluginUI::NormalizeEditedZoomLimits(equalLimits.minZoomRatio, equalLimits.maxZoomRatio, false);
		equalLimits.absoluteZoomLimits = true;
		std::stringstream equalLimitsJson;
		WriteSettings(equalLimitsJson, equalLimits);
		Settings loadedEqualLimits;
		TEST_REQUIRE_FALSE(equalLimits.maxZoomRatio != equalLimits.minZoomRatio ||
			!ReadSettings(equalLimitsJson, loadedEqualLimits) ||
			!CalculateZoomBounds(2.0F, loadedEqualLimits, minimum, maximum) ||
			minimum != 1.3F || maximum != minimum);
		equalLimits.minZoomRatio = 1.301F;
		equalLimits.maxZoomRatio = 1.3F;
		PluginUI::NormalizeEditedZoomLimits(equalLimits.minZoomRatio, equalLimits.maxZoomRatio, true);
		TEST_REQUIRE_FALSE(ValidSettings(equalLimits));
		TEST_REQUIRE_FALSE(!ReFinedZoom::CalculateZoomBounds(1.5F, settings, minimum, maximum) ||
			minimum != 1.5F || maximum != 1.5F);
		settings.minZoomRatio = 0.5F;
		settings.maxZoomRatio = 2.0F;
		TEST_REQUIRE_FALSE(!ReFinedZoom::CalculateZoomBounds(2.0F, settings, minimum, maximum) ||
			minimum != 1.0F || maximum != 4.0F);
		settings.absoluteZoomLimits = true;
		TEST_REQUIRE_FALSE(!ReFinedZoom::CalculateZoomBounds(2.0F, settings, minimum, maximum) ||
			minimum != 0.5F || maximum != 2.0F ||
			!ReFinedZoom::CalculateZoomBounds(0.25F, settings, minimum, maximum) ||
			minimum != 0.5F || maximum != 2.0F ||
			!ReFinedZoom::CalculateZoomBounds(std::numeric_limits<float>::max(), settings, minimum, maximum) ||
			minimum != 0.5F || maximum != 2.0F ||
			ReFinedZoom::CalculateZoomBounds(0.0F, settings, minimum, maximum));
		settings.absoluteZoomLimits = false;
		settings.minZoomRatio = 3.0F;
		TEST_REQUIRE_FALSE(ReFinedZoom::ValidSettings(settings));
		settings.minZoomRatio = 0.5F;
		settings.zoomStep = 0.0F;
		TEST_REQUIRE_FALSE(ReFinedZoom::ValidSettings(settings));
		settings.zoomStep = 0.5F;
		settings.pitch = std::numeric_limits<float>::quiet_NaN();
		TEST_REQUIRE_FALSE(ReFinedZoom::ValidSettings(settings));
		settings.pitch = 181.0F;
		TEST_REQUIRE_FALSE(ReFinedZoom::ValidSettings(settings));
		settings.pitch = 0.0F;
		settings.offsetZ = std::numeric_limits<float>::infinity();
		TEST_REQUIRE_FALSE(ReFinedZoom::ValidSettings(settings));
		settings.offsetZ = 0.0F;
		TEST_REQUIRE_FALSE(ReFinedZoom::CalculateZoomBounds(0.0F, settings, minimum, maximum) ||
			ReFinedZoom::CalculateZoomBounds(std::numeric_limits<float>::max(), settings, minimum, maximum));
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
		ReFinedZoom::WriteSettings(saved, settings);
		ReFinedZoom::Settings loaded;
		TEST_REQUIRE_FALSE(!ReFinedZoom::ReadSettings(saved, loaded) ||
			loaded.zoomStep != settings.zoomStep || loaded.minZoomRatio != settings.minZoomRatio ||
			loaded.maxZoomRatio != settings.maxZoomRatio || loaded.offsetX != settings.offsetX ||
			loaded.offsetY != settings.offsetY || loaded.offsetZ != settings.offsetZ ||
			loaded.yaw != settings.yaw || loaded.pitch != settings.pitch || loaded.roll != settings.roll ||
			loaded.staticOptics != settings.staticOptics || loaded.absoluteZoomLimits != settings.absoluteZoomLimits ||
			loaded.absoluteOffset != settings.absoluteOffset ||
			loaded.seeThroughScopes != settings.seeThroughScopes || loaded.rememberZoomLevel != settings.rememberZoomLevel ||
			loaded.layer != settings.layer ||
			loaded.priority != settings.priority);
		const std::string legacyJson =
			"{\"zoomStep\":0.5,\"minZoomRatio\":1,\"maxZoomRatio\":4,"
			"\"offsetX\":0,\"offsetY\":0,\"offsetZ\":0,\"yaw\":0,\"pitch\":0,\"roll\":0,"
			"\"absoluteOffset\":false}";
		std::istringstream legacy(legacyJson);
		TEST_REQUIRE_FALSE(!ReFinedZoom::ReadSettings(legacy, loaded) || loaded.maxZoomRatio != 4.0F ||
			!loaded.staticOptics || loaded.absoluteZoomLimits || loaded.absoluteOffset ||
			!loaded.seeThroughScopes || loaded.rememberZoomLevel || loaded.powerArmorOnly ||
			loaded.layer != 0 || loaded.priority != 0 || !loaded.weaponRules.empty());
		// absoluteOffset is required; JSON without it is rejected.
		std::istringstream missingAbsoluteOffset(legacyJson.substr(0, legacyJson.size() - std::string(",\"absoluteOffset\":false}").size()) + "}");
		TEST_REQUIRE_FALSE(ReFinedZoom::ReadSettings(missingAbsoluteOffset, loaded));
		const std::string fields = legacyJson.substr(1);
		Settings armorSettings;
		armorSettings.powerArmorOnly = true;
		std::stringstream armorSaved;
		WriteSettings(armorSaved, armorSettings);
		Settings armorRestored;
		TEST_REQUIRE_FALSE(!ReadSettings(armorSaved, armorRestored) || !armorRestored.powerArmorOnly);
		std::istringstream invalidArmor("{\"powerArmorOnly\":0," + fields);
		std::istringstream duplicateArmor("{\"powerArmorOnly\":true,\"powerArmorOnly\":false," + fields);
		TEST_REQUIRE_FALSE(ReadSettings(invalidArmor, armorRestored) || ReadSettings(duplicateArmor, armorRestored));
		Settings withRules;
		withRules.weaponRules = { matching, { { "Another.esl", 0xABC }, {} } };
		std::stringstream savedRules;
		WriteSettings(savedRules, withRules);
		Settings restoredRules;
		TEST_REQUIRE_FALSE(savedRules.str().find("\"localId\": \"0x000123\"") == std::string::npos ||
			savedRules.str().find("\"localId\": \"0x000456\"") == std::string::npos ||
			savedRules.str().find("\"localId\": \"0x000ABC\"") == std::string::npos ||
			!ReadSettings(savedRules, restoredRules) || restoredRules.weaponRules.size() != 2 ||
			!SameProfileForm(restoredRules.weaponRules[0].weapon, matching.weapon) ||
			restoredRules.weaponRules[0].attachments.size() != 2 ||
			!SameProfileForm(restoredRules.weaponRules[0].attachments[1], matching.attachments[1]) ||
			!restoredRules.weaponRules[1].attachments.empty());
		std::istringstream reorderedRules(
			"{\"weaponRules\":[{\"attachments\":[{\"localId\":\"0x456\",\"plugin\":\"Optics.esm\"}],"
			"\"keywords\":[],\"weapon\":{\"localId\":\"0x123\",\"plugin\":\"Weapons.esp\"}}]," + fields);
		std::istringstream keywordRule(
			"{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\",\"localId\":\"0x123\"},"
			"\"attachments\":[],\"keywords\":[\"VATSEnabled\", \"CanBurn\"]}]," + fields);
		TEST_REQUIRE_FALSE(!ReadSettings(keywordRule, restoredRules) || restoredRules.weaponRules.size() != 1 ||
			restoredRules.weaponRules[0].keywords.size() != 2 ||
			restoredRules.weaponRules[0].keywords[0] != "VATSEnabled" ||
			restoredRules.weaponRules[0].keywords[1] != "CanBurn");
		std::istringstream emptyKeyword(
			"{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\",\"localId\":\"0x123\"},"
			"\"attachments\":[],\"keywords\":[\"\"]}]," + fields);
		TEST_REQUIRE_FALSE(ReadSettings(emptyKeyword, restoredRules));
		TEST_REQUIRE_FALSE(!ReadSettings(reorderedRules, restoredRules) || restoredRules.weaponRules.size() != 1 ||
			!MatchesProfileRules({ 0, 0, restoredRules.weaponRules }, weapon));
		std::istringstream anyWeaponRule(
			"{\"weaponRules\":[{\"weapon\":{\"plugin\":\"\",\"localId\":\"0x000000\"},"
			"\"attachments\":[],\"keywords\":[]}]," + fields);
		Settings anyWeaponRestored;
		const bool anyWeaponRead = ReadSettings(anyWeaponRule, anyWeaponRestored);
		TEST_REQUIRE_FALSE(!anyWeaponRead || anyWeaponRestored.weaponRules.size() != 1 ||
			!anyWeaponRestored.weaponRules[0].weapon.plugin.empty() ||
			!MatchesProfileRules({ 0, 0, anyWeaponRestored.weaponRules }, weapon));
		Settings anyWeaponSettings;
		anyWeaponSettings.weaponRules = { matching };
		anyWeaponSettings.weaponRules[0].weapon = ProfileForm{};
		std::stringstream clearedWeaponSaved;
		WriteSettings(clearedWeaponSaved, anyWeaponSettings);
		TEST_REQUIRE_FALSE(clearedWeaponSaved.str().find("\"localId\": \"0x000000\"") == std::string::npos ||
			!ReadSettings(clearedWeaponSaved, restoredRules) ||
			!restoredRules.weaponRules[0].weapon.plugin.empty());
		std::istringstream mixedCaseHex(
			"{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\",\"localId\":\"0X0000aBcD\"},"
			"\"attachments\":[],\"keywords\":[]}]," + fields);
		TEST_REQUIRE_FALSE(!ReadSettings(mixedCaseHex, restoredRules) || restoredRules.weaponRules[0].weapon.localId != 0xABCD);
		const std::vector<std::string> invalidHexIds{
			"0x", "123", "0x12G4", "0x1000000", "0x100000000", "0x-1"
		};
		for (const auto& id : invalidHexIds) {
			std::istringstream invalidHex("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
				"\"localId\":\"" + id + "\"},\"attachments\":[],\"keywords\":[]}]," + fields);
			TEST_REQUIRE_FALSE(ReadSettings(invalidHex, restoredRules));
		}
		std::istringstream decimalWeapon("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
			"\"localId\":291},\"attachments\":[],\"keywords\":[]}]," + fields);
		std::istringstream decimalAttachment("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
			"\"localId\":\"0x123\"},\"attachments\":[{\"plugin\":\"Optics.esm\",\"localId\":1110}],\"keywords\":[]}]," + fields);
		TEST_REQUIRE_FALSE(ReadSettings(decimalWeapon, restoredRules) || ReadSettings(decimalAttachment, restoredRules));
		std::istringstream invalidRule("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"bad/name.esp\","
			"\"localId\":\"0x1\"},\"attachments\":[],\"keywords\":[]}]," + fields);
		std::istringstream invalidId("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
			"\"localId\":\"0x1000000\"},\"attachments\":[],\"keywords\":[]}]," + fields);
		std::istringstream missingRuleField("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
			"\"localId\":\"0x1\"}}]," + fields);
		std::istringstream trailingRuleComma("{\"weaponRules\":[{\"weapon\":{\"plugin\":\"Weapons.esp\","
			"\"localId\":\"0x1\"},\"attachments\":[],\"keywords\":[]},]," + fields);
		TEST_REQUIRE_FALSE(ReadSettings(invalidRule, restoredRules) || ReadSettings(invalidId, restoredRules) ||
			ReadSettings(missingRuleField, restoredRules) || ReadSettings(trailingRuleComma, restoredRules));
		std::istringstream enabled("{\"staticOptics\":true," + fields);
		TEST_REQUIRE_FALSE(!ReFinedZoom::ReadSettings(enabled, loaded) || !loaded.staticOptics || loaded.absoluteZoomLimits);
		std::stringstream enabledSaved;
		ReFinedZoom::WriteSettings(enabledSaved, loaded);
		ReFinedZoom::Settings enabledReloaded;
		TEST_REQUIRE_FALSE(!ReFinedZoom::ReadSettings(enabledSaved, enabledReloaded) || !enabledReloaded.staticOptics ||
			enabledReloaded.absoluteZoomLimits || !enabledReloaded.seeThroughScopes);
		std::istringstream absoluteFirst("{\"absoluteZoomLimits\":true,\"staticOptics\":false," + fields);
		TEST_REQUIRE_FALSE(!ReFinedZoom::ReadSettings(absoluteFirst, loaded) || !loaded.absoluteZoomLimits || loaded.staticOptics);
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
		TEST_REQUIRE_FALSE(ReFinedZoom::ReadSettings(invalidFlag, loaded) || ReFinedZoom::ReadSettings(duplicateFlag, loaded) ||
			ReFinedZoom::ReadSettings(invalidAbsolute, loaded) || ReFinedZoom::ReadSettings(duplicateAbsolute, loaded) ||
			ReFinedZoom::ReadSettings(invalidSts, loaded) || ReFinedZoom::ReadSettings(duplicateSts, loaded) ||
			ReFinedZoom::ReadSettings(invalidRemember, loaded) || ReFinedZoom::ReadSettings(duplicateRemember, loaded) ||
			ReFinedZoom::ReadSettings(invalidLayer, loaded) || ReFinedZoom::ReadSettings(duplicateLayer, loaded) ||
			ReFinedZoom::ReadSettings(duplicatePriority, loaded) ||
			ReFinedZoom::ReadSettings(trailingComma, loaded));
		std::istringstream signedExtremes("{\"layer\":-2147483648,\"priority\":-2147483648," + fields);
		TEST_REQUIRE_FALSE(!ReFinedZoom::ReadSettings(signedExtremes, loaded) ||
			loaded.layer != std::numeric_limits<int>::min() || loaded.priority != std::numeric_limits<int>::min());
		loaded = settings;
		std::istringstream malformed("{\"zoomStep\":0.5}");
		TEST_REQUIRE_FALSE(ReFinedZoom::ReadSettings(malformed, loaded) || loaded.yaw != settings.yaw);
		std::stringstream extraSource;
		ReFinedZoom::WriteSettings(extraSource, settings);
		std::istringstream extra(extraSource.str() + "extra");
		TEST_REQUIRE_FALSE(ReFinedZoom::ReadSettings(extra, loaded));
		TEST_REQUIRE_FALSE(!ReFinedZoom::ValidProfileName("Long Range-1_a") || ReFinedZoom::ValidProfileName("") ||
			ReFinedZoom::ValidProfileName("..\\evil") || ReFinedZoom::ValidProfileName(" padded") ||
			ReFinedZoom::ValidProfileName(std::string(65, 'a')));
		TEST_REQUIRE_FALSE(ReFinedZoom::NextProfileName({}) != "Profile 1" ||
			ReFinedZoom::NextProfileName({ "profile 1", "Profile 3" }) != "Profile 2" ||
			ReFinedZoom::NextProfileName({ "Profile 1", "Profile 2" }) != "Profile 3");
		TEST_REQUIRE_FALSE(ReFinedZoom::ProfileDisplayName("Master settings") != "Master settings" ||
			ReFinedZoom::ProfileDisplayName("Default") != "Default");
		return true;
	}

	bool RuntimeHelpers()
	{
		using namespace ReFinedZoom;
		using namespace std::chrono_literals;
		ZoomHoldRepeat repeat;
		const ZoomHoldRepeat::Clock::time_point start{};
		repeat.Start(start);
		TEST_REQUIRE_FALSE(repeat.Update(start + 99ms, true) ||
			!repeat.Update(start + 100ms, true) ||
			repeat.Update(start + 199ms, true) ||
			!repeat.Update(start + 200ms, true));
		TEST_REQUIRE_FALSE(repeat.Update(start + 250ms, false) ||
			repeat.Update(start + 300ms, true) || repeat.Active());
		repeat.Start(start);
		TEST_REQUIRE_FALSE(!repeat.Update(start + 500ms, true) ||
			repeat.Update(start + 501ms, true) ||
			!repeat.Update(start + 600ms, true));
		repeat.Stop();
		TEST_REQUIRE_FALSE(repeat.Update(start + 700ms, true) || repeat.Active());
		repeat.Start(start + 700ms);
		TEST_REQUIRE_FALSE(repeat.Update(start + 799ms, true) ||
			!repeat.Update(start + 800ms, true));
		bool wasSighted = false;
		bool wasEnabled = true;
		using Action = ReFinedZoom::SeeThroughScopesAction;
		TEST_REQUIRE_FALSE(ReFinedZoom::GetSeeThroughScopesAction(false, false, wasSighted, wasEnabled) != Action::kNone ||
			ReFinedZoom::GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled) != Action::kPrevent ||
			ReFinedZoom::GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled) != Action::kNone ||
			ReFinedZoom::GetSeeThroughScopesAction(true, true, wasSighted, wasEnabled) != Action::kRestore ||
			ReFinedZoom::GetSeeThroughScopesAction(true, true, wasSighted, wasEnabled) != Action::kNone ||
			ReFinedZoom::GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled) != Action::kPrevent ||
			ReFinedZoom::GetSeeThroughScopesAction(false, true, wasSighted, wasEnabled) != Action::kNone ||
			ReFinedZoom::GetSeeThroughScopesAction(true, true, wasSighted, wasEnabled) != Action::kNone);
		TEST_REQUIRE_FALSE(GetSeeThroughScopesAction(true, true, wasSighted, wasEnabled, true) != Action::kNone ||
			GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled, true) != Action::kPrevent ||
			GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled, true) != Action::kPrevent ||
			GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled) != Action::kNone ||
			GetSeeThroughScopesAction(false, false, wasSighted, wasEnabled, true) != Action::kNone ||
			GetSeeThroughScopesAction(true, false, wasSighted, wasEnabled, true) != Action::kPrevent ||
			GetSeeThroughScopesAction(true, true, wasSighted, wasEnabled, true) != Action::kRestore);
		float modelFov = 70.0F;
		TEST_REQUIRE_FALSE(!ReFinedZoom::RestoreOwnedModelFov(true, true, 80.0F, 70.0F, &modelFov, 0.001F) ||
			modelFov != 80.0F);
		modelFov = 75.0F;
		TEST_REQUIRE_FALSE(!ReFinedZoom::RestoreOwnedModelFov(true, true, 80.0F, 70.0F, &modelFov, 0.001F) ||
			modelFov != 75.0F || ReFinedZoom::RestoreOwnedModelFov(true, true, 80.0F, 70.0F, nullptr, 0.001F) ||
			!ReFinedZoom::RestoreOwnedModelFov(false, true, 80.0F, 70.0F, nullptr, 0.001F));
		return true;
	}

}
