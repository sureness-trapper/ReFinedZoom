#pragma once

namespace FineZoom3::NodeDebugUI
{
	// Registers the debugger with F4SE Menu Framework; call from kPostLoad.
	void Register();
	// Runs queued UI commands; call on the game thread every frame.
	void ProcessPending();
	void Reset();
}
