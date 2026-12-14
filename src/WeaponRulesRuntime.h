#pragma once

#include "ProfileRules.h"

#include <optional>
#include <vector>

namespace ReFinedZoom
{
	enum class ProfileFormKind
	{
		kWeapon,
		kAttachment,
		kKeyword
	};

	struct SearchableProfileForm
	{
		ProfileForm form;
		std::string label;
		// Editor ID for keywords; empty for weapons and attachments.
		std::string editorId;
		ProfileFormKind kind{ ProfileFormKind::kWeapon };
	};

	std::optional<WeaponForProfile> ReadEquippedProfileWeapon();
	std::vector<SearchableProfileForm> ReadProfileFormCatalog();
}
