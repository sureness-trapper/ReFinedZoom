#pragma once

namespace ReFinedZoom::RuntimeAccess
{
	inline RE::PlayerControls* GetPlayerControls()
	{
		return RE::PlayerControls::GetSingleton();
	}

	inline RE::MenuControls* GetMenuControls()
	{
		return RE::MenuControls::GetSingleton();
	}

	inline RE::PlayerCamera* GetPlayerCamera()
	{
		return RE::PlayerCamera::GetSingleton();
	}

	inline RE::PlayerCharacter* GetPlayerCharacter()
	{
		// Preserve the previously used 1.10.163 binding; the fork uses a different OG ID.
		static REL::Relocation<RE::NiPointer<RE::PlayerCharacter>*> singleton{
			REL::VariantID{ 303410, 2690919, 4798212 }
		};
		return singleton->get();
	}

}
