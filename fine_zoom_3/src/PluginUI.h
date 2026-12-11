#pragma once

namespace FineZoom3
{
	struct AimPose;
}

namespace FineZoom3::PluginUI
{
	// Registers the plugin UI with F4SE Menu Framework; call from kPostLoad.
	void Register();
	void RegisterWeaponEvents();
	void GameLoaded(bool a_reloadProfiles);
	// Runs queued UI commands; call on the game thread every frame.
	void ProcessPending();
	void UpdateRotation(bool a_active, const AimPose& a_pose);
	void Reset();
}
