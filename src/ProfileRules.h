#pragma once

#include "Settings.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ReFinedZoom
{
	inline bool SameProfileForm(const ProfileForm& a_left, const ProfileForm& a_right)
	{
		return a_left.localId == a_right.localId && SameProfileName(a_left.plugin, a_right.plugin);
	}

	struct ProfileRules
	{
		std::int32_t layer{ 0 };
		std::int32_t priority{ 0 };
		std::vector<ProfileWeaponRule> weapons;
		bool powerArmorOnly{ false };
	};

	struct WeaponForProfile
	{
		ProfileForm weapon;
		std::vector<ProfileForm> attachments;
		bool inPowerArmor{ false };
		// Editor IDs of the keywords on the equipped weapon and its installed OMODs.
		std::vector<std::string> keywords;
	};

	struct ProfileCandidate
	{
		std::string name;
		ProfileRules rules;
	};

	inline bool SameWeaponSnapshot(const WeaponForProfile& a_left, const WeaponForProfile& a_right)
	{
		return a_left.inPowerArmor == a_right.inPowerArmor &&
			SameProfileForm(a_left.weapon, a_right.weapon) &&
			a_left.attachments.size() == a_right.attachments.size() &&
			std::all_of(a_left.attachments.begin(), a_left.attachments.end(), [&](const auto& attachment) {
				return std::any_of(a_right.attachments.begin(), a_right.attachments.end(), [&](const auto& other) {
					return SameProfileForm(attachment, other);
				});
			});
	}

	inline bool MatchesProfileRules(const ProfileRules& a_rules, const WeaponForProfile& a_weapon)
	{
		if (a_rules.powerArmorOnly && !a_weapon.inPowerArmor) {
			return false;
		}
		if (a_rules.weapons.empty()) {
			return true;
		}
		return std::any_of(a_rules.weapons.begin(), a_rules.weapons.end(), [&](const auto& rule) {
			// An empty rule weapon matches any weapon.
			const bool weaponMatches = rule.weapon.plugin.empty() || SameProfileForm(rule.weapon, a_weapon.weapon);
			return weaponMatches && std::all_of(rule.attachments.begin(), rule.attachments.end(), [&](const auto& required) {
					return std::any_of(a_weapon.attachments.begin(), a_weapon.attachments.end(),
						[&](const auto& attached) { return SameProfileForm(required, attached); });
				}) &&
				std::all_of(rule.keywords.begin(), rule.keywords.end(), [&](const auto& required) {
					return std::any_of(a_weapon.keywords.begin(), a_weapon.keywords.end(),
						[&](const auto& keyword) { return SameProfileName(required, keyword); });
				});
		});
	}

	inline std::vector<ProfileCandidate> WinningProfileLayers(
		const std::vector<ProfileCandidate>& a_profiles, const WeaponForProfile& a_weapon)
	{
		std::vector<ProfileCandidate> winners;
		for (const auto& candidate : a_profiles) {
			if (!MatchesProfileRules(candidate.rules, a_weapon)) {
				continue;
			}
			const auto found = std::find_if(winners.begin(), winners.end(), [&](const auto& winner) {
				return winner.rules.layer == candidate.rules.layer;
			});
			if (found == winners.end()) {
				winners.push_back(candidate);
			} else if (candidate.rules.priority > found->rules.priority ||
				(candidate.rules.priority == found->rules.priority &&
					std::lexicographical_compare(candidate.name.begin(), candidate.name.end(),
						found->name.begin(), found->name.end(), [](char a, char b) {
							const auto lower = [](char c) {
								return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
							};
							return lower(a) < lower(b);
						}))) {
				*found = candidate;
			}
		}
		std::sort(winners.begin(), winners.end(), [](const auto& a, const auto& b) {
			return a.rules.layer < b.rules.layer;
		});
		return winners;
	}

	inline std::string NextWinningProfile(const std::vector<ProfileCandidate>& a_winners, const std::string& a_active)
	{
		if (a_winners.empty()) {
			return {};
		}
		const auto found = std::find_if(a_winners.begin(), a_winners.end(), [&](const auto& candidate) {
			return SameProfileName(candidate.name, a_active);
		});
		return (found == a_winners.end() || found + 1 == a_winners.end()) ?
			a_winners.front().name : (found + 1)->name;
	}

	inline std::string MatchingProfileForLayer(const std::vector<ProfileCandidate>& a_winners, std::int32_t a_layer)
	{
		const auto found = std::find_if(a_winners.begin(), a_winners.end(), [&](const auto& candidate) {
			return candidate.rules.layer == a_layer;
		});
		if (found != a_winners.end()) {
			return found->name;
		}
		return a_winners.empty() ? std::string{} : a_winners.front().name;
	}

	enum class ProfileUpdateAction
	{
		kNone,
		kActivate,
		kDefaults
	};

	struct ProfileUpdate
	{
		ProfileUpdateAction action;
		std::string name;
	};

	inline ProfileUpdate SelectProfileUpdate(const std::vector<ProfileCandidate>& a_winners,
		const std::string& a_active, std::int32_t a_layer, bool a_weaponChanged)
	{
		const auto name = MatchingProfileForLayer(a_winners, a_layer);
		if (name.empty()) {
			return { !a_active.empty() || a_weaponChanged ? ProfileUpdateAction::kDefaults : ProfileUpdateAction::kNone, {} };
		}
		return { SameProfileName(name, a_active) ? ProfileUpdateAction::kNone : ProfileUpdateAction::kActivate, name };
	}
}
