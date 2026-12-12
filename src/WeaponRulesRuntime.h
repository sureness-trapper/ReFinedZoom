#pragma once

#include "ProfileRules.h"

#include <optional>
#include <vector>

namespace ReFinedZoom
{
	struct SearchableProfileForm
	{
		ProfileForm form;
		std::string label;
		bool weapon{ false };
	};

	std::optional<WeaponForProfile> ReadEquippedProfileWeapon();
	std::vector<SearchableProfileForm> ReadProfileFormCatalog();
}
