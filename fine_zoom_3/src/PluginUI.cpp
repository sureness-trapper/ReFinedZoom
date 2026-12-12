#include "PluginUIInternal.h"

namespace FineZoom3::PluginUI
{
	namespace Detail
	{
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
			g_settingsWindow->IsOpen = !g_settingsWindow->IsOpen.load();
			ScheduleGameTask();
		}

		void __stdcall OnProfileHotkey()
		{
			QueueCommand({ CommandType::kCycleProfile });
		}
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
		if (F4SEMenuFramework::Hotkeys::Register(kSettingsHotkeyId, DIK::F6, OnHotkey) < 0) {
			logger::error("Failed to register ReFined Zoom settings hotkey");
		}
		if (F4SEMenuFramework::Hotkeys::Register(kProfileHotkeyId, DIK::Mouse4, OnProfileHotkey) < 0) {
			logger::error("Failed to register ReFined Zoom profile hotkey");
		}
		PublishProfiles();
		logger::info("Registered ReFined Zoom node debugger with F4SE Menu Framework");
		spdlog::default_logger()->flush();
	}

	void ProcessPending()
	{
		ProcessPendingCommands();
		ProcessWeaponEvents();
	}

	void UpdateRotation(bool a_active, const AimPose& a_pose)
	{
		UpdateHelperRotation(a_active, a_pose);
	}

	void Reset()
	{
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
