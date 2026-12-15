#include "PluginUIInternal.h"

#include <array>
#include <Windows.h>
#include <Xinput.h>

namespace ReFinedZoom::PluginUI
{
	namespace Detail
	{
		struct ZoomRepeatState
		{
			ZoomHoldRepeat repeat;
			unsigned int code{ 0 };
			unsigned int modifiers{ 0 };
			bool gamepad{ false };
			bool zoomOut{ false };
		};

		std::array<ZoomRepeatState, 4> g_zoomRepeats;
		std::atomic<std::uint64_t> g_zoomRepeatGeneration{ 0 };
		std::uint64_t g_processedZoomRepeatGeneration{ 0 };

		bool GameHasFocus()
		{
			DWORD processId = 0;
			const auto foreground = GetForegroundWindow();
			if (foreground) {
				GetWindowThreadProcessId(foreground, &processId);
			}
			return processId == GetCurrentProcessId();
		}

		bool ZoomHotkeysAllowed()
		{
			const auto* ui = RE::UI::GetSingleton();
			return ui && !ui->GameIsPaused() && GameHasFocus() &&
				!F4SEMenuFramework::IsAnyBlockingWindowOpened();
		}

		unsigned int CurrentKeyboardModifiers()
		{
			unsigned int modifiers = 0;
			if (GetAsyncKeyState(VK_CONTROL) & 0x8000) {
				modifiers |= HotkeyMod::Ctrl;
			}
			if (GetAsyncKeyState(VK_SHIFT) & 0x8000) {
				modifiers |= HotkeyMod::Shift;
			}
			if (GetAsyncKeyState(VK_MENU) & 0x8000) {
				modifiers |= HotkeyMod::Alt;
			}
			return modifiers;
		}

		bool KeyboardOrMouseHeld(unsigned int a_code)
		{
			unsigned int key = 0;
			switch (a_code) {
			case DIK::MouseLeft: key = VK_LBUTTON; break;
			case DIK::MouseRight: key = VK_RBUTTON; break;
			case DIK::MouseMiddle: key = VK_MBUTTON; break;
			case DIK::Mouse4: key = VK_XBUTTON1; break;
			case DIK::Mouse5: key = VK_XBUTTON2; break;
			default: {
				const auto scanCode = (a_code & 0x80) ? (0xE000 | (a_code & 0x7F)) : a_code;
				key = MapVirtualKeyW(scanCode, MAPVK_VSC_TO_VK_EX);
				break;
			}
			}
			if (a_code != 0 && key == 0) {
				logger::warn("Cannot track held zoom key: unknown scan code 0x{:X}", a_code);
			}
			return key != 0 && (GetAsyncKeyState(static_cast<int>(key)) & 0x8000) != 0;
		}

		bool GamepadHeld(unsigned int a_code)
		{
			using GetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
			constexpr const wchar_t* dlls[] = {
				L"xinput1_3.dll", L"xinput1_4.dll", L"xinput9_1_0.dll", L"xinputuap.dll"
			};
			bool available = false;
			for (const auto* dll : dlls) {
				const auto module = GetModuleHandleW(dll);
				const auto getState = module ? reinterpret_cast<GetState>(GetProcAddress(module, "XInputGetState")) : nullptr;
				if (!getState) {
					continue;
				}
				available = true;
				for (DWORD index = 0; index < XUSER_MAX_COUNT; ++index) {
					XINPUT_STATE state{};
					if (getState(index, &state) == ERROR_SUCCESS) {
						if (a_code == GamepadCode::LeftTrigger) {
							return state.Gamepad.bLeftTrigger >= 128;
						}
						if (a_code == GamepadCode::RightTrigger) {
							return state.Gamepad.bRightTrigger >= 128;
						}
						return (state.Gamepad.wButtons & a_code) != 0;
					}
				}
			}
			if (!available) {
				logger::warn("Cannot track held controller zoom button: XInput is unavailable");
			}
			return false;
		}

		bool ZoomBindingHeld(const ZoomRepeatState& a_state)
		{
			const auto modifiers = CurrentKeyboardModifiers();
			if (a_state.modifiers != 0 && a_state.modifiers != modifiers) {
				return false;
			}
			return a_state.gamepad ? GamepadHeld(a_state.code) : KeyboardOrMouseHeld(a_state.code);
		}

		void SynchronizeZoomRepeats(std::uint64_t a_generation)
		{
			if (a_generation != g_processedZoomRepeatGeneration) {
				for (auto& state : g_zoomRepeats) {
					state.repeat.Stop();
				}
				g_processedZoomRepeatGeneration = a_generation;
			}
		}

		void StartZoomRepeat(const Commands::AdjustZoom& a_command)
		{
			const auto generation = g_zoomRepeatGeneration.load();
			SynchronizeZoomRepeats(generation);
			if (a_command.generation != generation || !ZoomHotkeysAllowed()) {
				return;
			}
			const auto index = (a_command.zoomOut ? 2U : 0U) + (a_command.gamepad ? 1U : 0U);
			auto& state = g_zoomRepeats[index];
			state.repeat.Stop();
			if (!HandleZoomStep(a_command.zoomOut)) {
				return;
			}
			state.code = a_command.code;
			state.modifiers = a_command.modifiers;
			state.gamepad = a_command.gamepad;
			state.zoomOut = a_command.zoomOut;
			state.repeat.Start(ZoomHoldRepeat::Clock::now());
		}

		void __stdcall OnFrameworkMenuEvent(F4SEMenuFramework::Events::Type a_type)
		{
			if (a_type == F4SEMenuFramework::Events::kOpenMenu ||
				a_type == F4SEMenuFramework::Events::kCloseMenu) {
				CancelZoomRepeats();
			}
		}

		// The ImGui callback runs on the render thread; it only reads this snapshot and
		// queues commands. All scene-graph access happens on the game thread.
		std::mutex g_uiMutex;
		std::vector<UiNode> g_uiNodes;
		std::int32_t g_uiSelected{ -1 };
		bool g_uiTestActive{ false };
		std::string g_uiStatus;
		std::vector<Command> g_commands;
		Settings g_uiSettings;
		Settings g_pendingUiSettings;
		bool g_hasPendingUiSettings{ false };
		std::vector<std::string> g_uiProfiles;
		std::vector<std::string> g_uiWinners;
		bool g_uiWeaponAvailable{ false };
	bool g_uiWeaponHasZoomData{ false };
	std::atomic<bool> g_createForWeaponNeedsEval{ false };
		std::string g_uiActiveProfile;
		std::string g_uiRunningProfile;
		std::uint64_t g_uiProfileGeneration{ 0 };
		std::shared_ptr<const std::vector<SearchableProfileForm>> g_uiFormCatalog;
		MENU_WINDOW g_window{ nullptr };
		MENU_WINDOW g_settingsWindow{ nullptr };
		std::atomic<bool> g_previewTaskPending{ false };

		void SetStatus(const std::string& a_status)
		{
			std::lock_guard lock{ g_uiMutex };
			g_uiStatus = a_status;
		}

		void ScheduleGameTask()
		{
			if (const auto* task = F4SE::GetTaskInterface()) {
				if (!g_previewTaskPending.exchange(true)) {
					task->AddTask([] {
						g_previewTaskPending = false;
						ProcessPendingCommands();
						ProcessWeaponEvents();
						UpdateHelperRotation(IsAimPoseActive(), CurrentAimPose());
					});
				}
			} else {
				SetStatus("F4SE task interface unavailable; settings cannot be applied while controls are blocked.");
				logger::error("Cannot schedule UI actions: F4SE task interface unavailable");
			}
		}

		void QueueCommand(const Command& a_command)
		{
			{
				std::lock_guard lock{ g_uiMutex };
				g_commands.push_back(a_command);
			}
			ScheduleGameTask();
		}

		void __stdcall OnHotkey()
		{
			if (!g_settingsWindow) {
				return;
			}
			CancelZoomRepeats();
			g_settingsWindow->IsOpen = !g_settingsWindow->IsOpen.load();
			ScheduleGameTask();
		}

		void __stdcall OnProfileHotkey()
		{
			QueueCommand(Commands::CycleProfile{});
		}

		void QueueZoomHotkey(bool a_zoomOut, bool a_gamepad, const char* a_id)
		{
			const auto code = F4SEMenuFramework::Hotkeys::GetBinding(a_id);
			if (code == 0) {
				logger::error("Cannot read zoom hotkey binding '{}'", a_id);
				return;
			}
			QueueCommand(Commands::AdjustZoom{ a_zoomOut, a_gamepad, code,
				F4SEMenuFramework::Hotkeys::GetModifiers(a_id), g_zoomRepeatGeneration.load() });
		}

		void __stdcall OnZoomInHotkey() { QueueZoomHotkey(false, false, kZoomInHotkeyId); }
		void __stdcall OnZoomInGamepadHotkey() { QueueZoomHotkey(false, true, kZoomInGamepadHotkeyId); }
		void __stdcall OnZoomOutHotkey() { QueueZoomHotkey(true, false, kZoomOutHotkeyId); }
		void __stdcall OnZoomOutGamepadHotkey() { QueueZoomHotkey(true, true, kZoomOutGamepadHotkeyId); }
	}

	using namespace Detail;

	void Register()
	{
		if (!F4SEMenuFramework::IsInstalled()) {
			logger::warn("F4SE Menu Framework is not loaded; the in-game node debugger is disabled");
			spdlog::default_logger()->flush();
			return;
		}

		F4SEMenuFramework::SetSection("ReFined Zoom");
		InitializeProfileManager();
		g_uiSettings = GetSettings();
		F4SEMenuFramework::AddSectionItem("Settings", RenderSettingsSection);
		F4SEMenuFramework::AddSectionItem("Node Debugger", RenderContent);
		g_window = F4SEMenuFramework::AddWindow(RenderWindow, true);
		g_settingsWindow = F4SEMenuFramework::AddWindow(RenderSettingsWindow, true);
		if (!g_window || !g_settingsWindow) {
			logger::error("Failed to create one or more ReFined Zoom windows");
		}
		const auto registerHotkey = [](const char* a_id, unsigned int a_default,
									   F4SEMenuFramework::Hotkeys::HotkeyCallback a_callback, bool a_gamepad) {
			const auto handle = a_gamepad ?
				F4SEMenuFramework::Hotkeys::RegisterGamepad(a_id, a_default, a_callback) :
				F4SEMenuFramework::Hotkeys::Register(a_id, a_default, a_callback);
			if (handle < 0) {
				logger::error("Failed to register ReFined Zoom hotkey '{}'", a_id);
			}
		};
		registerHotkey(kSettingsHotkeyId, DIK::F6, OnHotkey, false);
		registerHotkey(kSettingsGamepadHotkeyId, GamepadCode::None, OnHotkey, true);
		registerHotkey(kProfileHotkeyId, DIK::Mouse4, OnProfileHotkey, false);
		registerHotkey(kProfileGamepadHotkeyId, GamepadCode::B, OnProfileHotkey, true);
		registerHotkey(kZoomInHotkeyId, DIK::None, OnZoomInHotkey, false);
		registerHotkey(kZoomInGamepadHotkeyId, GamepadCode::DpadUp, OnZoomInGamepadHotkey, true);
		registerHotkey(kZoomOutHotkeyId, DIK::None, OnZoomOutHotkey, false);
		registerHotkey(kZoomOutGamepadHotkeyId, GamepadCode::DpadDown, OnZoomOutGamepadHotkey, true);
		if (F4SEMenuFramework::Events::Register(OnFrameworkMenuEvent) < 0) {
			logger::error("Failed to register ReFined Zoom menu events for zoom repeat cancellation");
		}
		PublishProfiles();
		logger::info("Registered ReFined Zoom node debugger with F4SE Menu Framework");
		spdlog::default_logger()->flush();
	}

	void ProcessPending()
	{
		ProcessPendingCommands();
		ProcessWeaponEvents();
		static bool s_wasOpen = false;
		const bool isOpen = g_settingsWindow && g_settingsWindow->IsOpen.load();
		if (isOpen && !s_wasOpen) {
			g_createForWeaponNeedsEval = true;
		}
		s_wasOpen = isOpen;
	}

	void CancelZoomRepeats()
	{
		++g_zoomRepeatGeneration;
	}

	void UpdateZoomRepeats()
	{
		const auto generation = g_zoomRepeatGeneration.load();
		SynchronizeZoomRepeats(generation);
		if (!ZoomHotkeysAllowed()) {
			for (auto& state : g_zoomRepeats) {
				state.repeat.Stop();
			}
			return;
		}
		const auto now = ZoomHoldRepeat::Clock::now();
		for (auto& state : g_zoomRepeats) {
			if (g_zoomRepeatGeneration.load() != generation) {
				break;
			}
			if (state.repeat.Active() && state.repeat.Update(now, ZoomBindingHeld(state))) {
				if (!HandleZoomStep(state.zoomOut)) {
					state.repeat.Stop();
				}
			}
		}
	}

	void UpdateRotation(bool a_active, const AimPose& a_pose)
	{
		UpdateHelperRotation(a_active, a_pose);
	}

	void Reset()
	{
		CancelZoomRepeats();
		ResetProfileManager();
		{
			std::lock_guard lock{ g_uiMutex };
			g_commands.clear();
		}
		RestoreTest();
		UpdateHelperRotation(false, {});
		ResetNodes();
		SetStatus("Scene reset. Press Scan after loading.");
		if (g_window) {
			g_window->IsOpen = false;
		}
		if (g_settingsWindow) {
			g_settingsWindow->IsOpen = false;
		}
	}

}
