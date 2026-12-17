#pragma once

#include "PluginUI.h"
#include "RotationMath.h"
#include "Settings.h"
#include "WeaponRulesRuntime.h"
#include "ZoomController.h"
#include "third_party/F4SEMenuFramework.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace ReFinedZoom::PluginUI::Detail
{
	struct UiNode
	{
		std::string name;
		std::string path;
		std::uint32_t depth{ 0 };
	};

	namespace Commands
	{
		struct Scan {};
		struct Select { std::int32_t index; };
		struct Apply { RotationAngles angles; };
		struct InsertHelper { RotationAngles angles; };
		struct Restore {};
		struct UpdateSettings
		{
			Settings settings;
			std::string sourceProfile;
			std::uint64_t sourceGeneration;
		};
		struct LoadProfile { std::string name; };
		struct SaveProfile
		{
			Settings settings;
			std::string name;
			std::string sourceProfile;
			std::uint64_t sourceGeneration;
		};
		struct CreateProfile { std::string name; };
		// Creates a profile seeded for the equipped weapon: weapon rule,
		// absolute offsets from the weapon's camera offset, and a one-time
		// forced activation that ignores layer and priority.
		struct CreateWeaponProfile { std::string name; };
		struct DuplicateProfile
		{
			Settings settings;
			std::string name;
			std::string sourceProfile;
			std::uint64_t sourceGeneration;
		};
		struct DeleteProfile { std::string name; };
		struct CycleProfile {};
		struct AdjustZoom
		{
			bool zoomOut;
			bool gamepad;
			unsigned int code;
			unsigned int modifiers;
			std::uint64_t generation;
		};
		struct RefreshFormCatalog {};
		struct FillCameraOffset {};
	}

	using Command = std::variant<Commands::Scan, Commands::Select, Commands::Apply,
		Commands::InsertHelper, Commands::Restore, Commands::UpdateSettings,
		Commands::LoadProfile, Commands::SaveProfile, Commands::CreateProfile,
		Commands::DuplicateProfile, Commands::DeleteProfile, Commands::CycleProfile, Commands::AdjustZoom,
		Commands::RefreshFormCatalog, Commands::FillCameraOffset, Commands::CreateWeaponProfile>;

	struct UiProfile
	{
		std::string name;
		std::uint64_t generation;
		bool active;
	};

	// Published snapshots and queued commands cross the game/render thread boundary.
	extern std::mutex g_uiMutex;
	extern std::vector<UiNode> g_uiNodes;
	extern std::int32_t g_uiSelected;
	extern bool g_uiTestActive;
	extern std::string g_uiStatus;
	extern std::vector<Command> g_commands;
	extern std::atomic<bool> g_hasPendingCommands;
	extern Settings g_uiSettings;
	extern Settings g_pendingUiSettings;
	extern bool g_hasPendingUiSettings;
	extern std::vector<std::string> g_uiProfiles;
	extern std::vector<std::string> g_uiWinners;
	extern bool g_uiWeaponAvailable;
	// True when the equipped weapon has zoom data, so its camera offset can be read.
	extern bool g_uiWeaponHasZoomData;
	extern std::string g_uiActiveProfile;
	extern std::string g_uiRunningProfile;
	extern std::uint64_t g_uiProfileGeneration;
	extern std::shared_ptr<const std::vector<SearchableProfileForm>> g_uiFormCatalog;
	extern MENU_WINDOW g_window;
	extern MENU_WINDOW g_settingsWindow;

	inline constexpr const char* kSettingsHotkeyId = "RefinedZoom.NodeDebugger";
	inline constexpr const char* kSettingsGamepadHotkeyId = "RefinedZoom.Settings.Gamepad";
	inline constexpr const char* kProfileHotkeyId = "RefinedZoom.NextProfile";
	inline constexpr const char* kProfileGamepadHotkeyId = "RefinedZoom.NextProfile.Gamepad";
	inline constexpr const char* kZoomInHotkeyId = "RefinedZoom.ZoomIn";
	inline constexpr const char* kZoomInGamepadHotkeyId = "RefinedZoom.ZoomIn.Gamepad";
	inline constexpr const char* kZoomOutHotkeyId = "RefinedZoom.ZoomOut";
	inline constexpr const char* kZoomOutGamepadHotkeyId = "RefinedZoom.ZoomOut.Gamepad";
	inline constexpr const char* kChestHelperName = "RefinedZoom_ChestHelper";

	// Profile pitch/yaw/roll drive the helper node's X/Y/Z axes in the root
	// frame; keep every AimPose -> RotationAngles conversion here so the live
	// rotation path and the NodeDebugger test path cannot drift apart.
	inline RotationAngles AimPoseAngles(const AimPose& a_pose)
	{
		return RotationAngles{ a_pose.pitch, a_pose.roll, a_pose.yaw };
	}

	RE::NiNode* GetOrInsertChestHelper(RE::NiAVObject* a_root, RE::NiAVObject* a_target, const RE::BSFixedString& a_targetName);
	void RestoreRotation();
	void SuspendRotationForTest(RE::NiAVObject* a_node);
	void MarkRotationDirty();
	void UpdateHelperRotation(bool a_active, const AimPose& a_pose);
	bool IsTestingHelper(RE::NiAVObject* a_root);
	void RestoreTest();
	void ScanNodes();
	void SelectNode(std::int32_t a_index);
	void ApplyTest(const RotationAngles& a_angles);
	void ApplyToChestHelper(const RotationAngles& a_angles);
	void PublishNodes();
	void ResetNodes();
	void __stdcall RenderContent();

	void SetStatus(const std::string& a_status);
	void ScheduleGameTask();
	void QueueCommand(const Command& a_command);
	void StartZoomRepeat(const Commands::AdjustZoom& a_command);
	void ProcessPendingCommands();
	void ProcessWeaponEvents();
	void InitializeProfileManager();
	void ResetProfileManager();
	void PublishProfiles(bool a_settingsChanged = false, const Settings* a_editorSettings = nullptr);
	UiProfile SyncUiSettings();
	void __stdcall RenderSettingsSection();
	void __stdcall RenderSettingsWindow();
	void __stdcall RenderWindow();
}
