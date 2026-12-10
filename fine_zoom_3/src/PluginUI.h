#pragma once

namespace FineZoom3::PluginUI
{
	// Registers the plugin UI with F4SE Menu Framework; call from kPostLoad.
	void Register();
	// Runs queued UI commands; call on the game thread every frame.
	void ProcessPending();
	void UpdateRotation(bool a_aiming);
	void Reset();
}
