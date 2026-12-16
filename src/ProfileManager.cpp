#include "PluginUIInternal.h"

#include <algorithm>
#include <cmath>

#include "RuntimeAccess.h"
#include "WeaponRulesRuntime.h"
#include "ZoomController.h"

namespace ReFinedZoom::PluginUI::Detail
{
	namespace
	{
		bool IsActiveProfile(const std::string& a_name)
		{
			return SameProfileName(a_name, GetActiveProfile());
		}
	}

	std::uint64_t g_profileGeneration{ 0 };
	std::string g_editProfile;
	std::optional<WeaponForProfile> g_equippedProfileWeapon;
	std::atomic<bool> g_weaponRefreshPending{ false };
	std::atomic<bool> g_gameSessionActive{ false };

	void InitializeProfileManager()
	{
		g_editProfile = GetActiveProfile();
	}

	void RequestWeaponRefresh()
	{
		if (g_gameSessionActive.load()) {
			g_weaponRefreshPending = true;
			ScheduleGameTask();
		}
	}

	class WeaponEventSink final :
		public RE::BSTEventSink<RE::ActorEquipManagerEvent::Event>,
		public RE::BSTEventSink<RE::BGSInventoryListEvent::Event>,
		public RE::BSTEventSink<RE::MenuOpenCloseEvent>,
		public RE::BSTEventSink<RE::TESFurnitureEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(
			const RE::ActorEquipManagerEvent::Event& a_event,
			RE::BSTEventSource<RE::ActorEquipManagerEvent::Event>*) override
		{
			if (a_event.actorAffected && a_event.actorAffected->GetFormID() == 0x14) {
				RequestWeaponRefresh();
			}
			return RE::BSEventNotifyControl::kContinue;
		}

		RE::BSEventNotifyControl ProcessEvent(
			const RE::BGSInventoryListEvent::Event&,
			RE::BSTEventSource<RE::BGSInventoryListEvent::Event>*) override
		{
			RequestWeaponRefresh();
			return RE::BSEventNotifyControl::kContinue;
		}

		RE::BSEventNotifyControl ProcessEvent(
			const RE::TESFurnitureEvent& a_event,
			RE::BSTEventSource<RE::TESFurnitureEvent>*) override
		{
			if (a_event.actor && a_event.actor->GetFormID() == 0x14) {
				RequestWeaponRefresh();
			}
			return RE::BSEventNotifyControl::kContinue;
		}

		RE::BSEventNotifyControl ProcessEvent(
			const RE::MenuOpenCloseEvent& a_event,
			RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
		{
			if (a_event.opening) {
				PluginUI::CancelZoomRepeats();
			}
			if (!a_event.opening &&
				(a_event.menuName == RE::ExamineMenu::MENU_NAME || a_event.menuName == RE::LoadingMenu::MENU_NAME)) {
				RequestWeaponRefresh();
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	WeaponEventSink g_weaponEventSink;
	RE::BGSInventoryList* g_inventoryEventSource{ nullptr };

	void DetachInventoryEvents()
	{
		auto* player = RuntimeAccess::GetPlayerCharacter();
		if (g_inventoryEventSource && player && player->inventoryList == g_inventoryEventSource) {
			g_inventoryEventSource->UnregisterSink(&g_weaponEventSink);
		}
		g_inventoryEventSource = nullptr;
	}

	void ResetProfileManager()
	{
		g_gameSessionActive = false;
		g_weaponRefreshPending = false;
		DetachInventoryEvents();
		g_equippedProfileWeapon.reset();
	}

	void BindInventoryEvents()
	{
		auto* player = RuntimeAccess::GetPlayerCharacter();
		auto* inventory = player ? player->inventoryList : nullptr;
		if (inventory && inventory == g_inventoryEventSource) {
			return;
		}
		DetachInventoryEvents();
		if (inventory) {
			inventory->RegisterSink(&g_weaponEventSink);
			g_inventoryEventSource = inventory;
		} else {
			logger::warn("Cannot subscribe to player inventory changes: inventory is unavailable");
		}
	}

	bool AnglesInRange(const RotationAngles& a_angles)
	{
		const auto valid = [](float a_value) {
			return std::isfinite(a_value) && a_value >= -180.0F && a_value <= 180.0F;
		};
		return valid(a_angles.x) && valid(a_angles.y) && valid(a_angles.z);
	}

	bool ApplySettings(const Settings& a_settings)
	{
		if (!ValidSettings(a_settings)) {
			SetStatus("Invalid settings; changes were not applied.");
			return false;
		}
		if (!CanApplyZoomSettings(a_settings)) {
			SetStatus("Settings exceed the current weapon's numeric range; changes were not applied.");
			logger::error("Settings exceed the current weapon's numeric range");
			return false;
		}
		if (a_settings.rememberZoomLevel != GetSettings().rememberZoomLevel) {
			SetRememberZoomLevel(a_settings.rememberZoomLevel);
		}
		SetSettings(a_settings);
		RefreshZoomSettings();
		RefreshModelFov();
		MarkRotationDirty();
		SetStatus("Settings applied. Use Save to keep changes.");
		return true;
	}

	bool ReadLayerCandidates(std::vector<ProfileCandidate>& a_candidates);

	void PublishProfiles(bool a_settingsChanged, const Settings* a_editorSettings)
	{
		auto profiles = ListProfiles();
		std::vector<ProfileCandidate> candidates;
		std::vector<std::string> winnerNames;
		if (g_equippedProfileWeapon && ReadLayerCandidates(candidates)) {
			const auto winners = WinningProfileLayers(candidates, *g_equippedProfileWeapon);
			for (const auto& winner : winners) {
				winnerNames.push_back(winner.name);
			}
		}
		std::lock_guard lock{ g_uiMutex };
		g_uiProfiles = std::move(profiles);
		g_uiWinners = std::move(winnerNames);
		g_uiWeaponAvailable = g_equippedProfileWeapon.has_value();
		RE::NiPoint3 cameraOffset{};
		g_uiWeaponHasZoomData = ReadEquippedCameraOffset(cameraOffset);
		g_uiActiveProfile = g_editProfile.empty() ? GetActiveProfile() : g_editProfile;
		g_uiRunningProfile = GetActiveProfile();
		g_uiProfileGeneration = g_profileGeneration;
		if (a_settingsChanged) {
			g_pendingUiSettings = a_editorSettings ? *a_editorSettings : GetSettings();
			g_hasPendingUiSettings = true;
		}
	}

	UiProfile SyncUiSettings()
	{
		std::lock_guard lock{ g_uiMutex };
		if (g_hasPendingUiSettings) {
			g_uiSettings = g_pendingUiSettings;
			g_hasPendingUiSettings = false;
		}
		return { g_uiActiveProfile, g_uiProfileGeneration,
			SameProfileName(g_uiActiveProfile, g_uiRunningProfile) };
	}

	bool ActivateLoadedProfile(const std::string& a_name, const Settings& a_settings)
	{
		if (!CanApplyZoomSettings(a_settings)) {
			SetStatus("Profile exceeds the current weapon's numeric range; it was not loaded.");
			return false;
		}
		const bool profileChanged = !IsActiveProfile(a_name);
		const bool rememberChanged = a_settings.rememberZoomLevel != GetSettings().rememberZoomLevel;
		if (!ActivateProfile(a_name, a_settings)) {
			SetStatus("Could not remember the active profile; it was not loaded. Check the log.");
			return false;
		}
		if (!a_settings.rememberZoomLevel) {
			ForgetProfileZoom(a_name);
		} else if (!profileChanged && rememberChanged) {
			SetRememberZoomLevel(true);
		}
		++g_profileGeneration;
		g_editProfile = a_name;
		RefreshZoomSettings(profileChanged);
		RefreshModelFov();
		MarkRotationDirty();
		PublishProfiles(true);
		return true;
	}

	bool ReadLayerCandidates(std::vector<ProfileCandidate>& a_candidates)
	{
		if (!ProfileCacheReady()) {
			SetStatus("Could not refresh the profile cache. Fix the profile files and reload the save; check the log.");
			return false;
		}
		for (const auto& name : ListProfiles()) {
			Settings settings;
			if (IsActiveProfile(name)) {
				settings = GetSettings();
			} else if (!LoadProfile(name, settings)) {
				logger::error("Could not read profile '{}'; skipping", name);
				continue;
			}
			a_candidates.push_back({ name, { settings.layer, settings.priority, settings.weaponRules, settings.powerArmorOnly } });
		}
		return true;
	}

	void EditProfileByName(const std::string& a_name)
	{
		Settings loaded;
		if (IsActiveProfile(a_name)) {
			loaded = GetSettings();
		} else if (!LoadProfile(a_name, loaded)) {
			SetStatus("Could not load profile for editing. Check the log.");
			return;
		}
		++g_profileGeneration;
		g_editProfile = a_name;
		PublishProfiles(true, &loaded);
		SetStatus("Editing profile. Use Save to keep changes.");
	}

	bool LoadProfileByName(const std::string& a_name)
	{
		Settings loaded;
		if (!LoadProfile(a_name, loaded)) {
			SetStatus("Could not load profile '" + ProfileDisplayName(a_name) + "'. Check the log.");
			return false;
		}
		if (!ActivateLoadedProfile(a_name, loaded)) {
			return false;
		}
		SetStatus("Loaded profile '" + ProfileDisplayName(a_name) + "'.");
		return true;
	}

	void CycleProfile()
	{
		if (!g_equippedProfileWeapon) {
			SetStatus("No equipped weapon is available for profile matching.");
			return;
		}
		std::vector<ProfileCandidate> profiles;
		if (!ReadLayerCandidates(profiles)) {
			return;
		}
		const auto winners = WinningProfileLayers(profiles, *g_equippedProfileWeapon);
		const auto next = NextWinningProfile(winners, GetActiveProfile());
		if (next.empty()) {
			return;
		}
		if (IsActiveProfile(next)) {
			SetStatus("No other profile to switch to.");
			return;
		}
		LoadProfileByName(next);
	}

	void UpdateWeaponProfile(bool a_force = false)
	{
		auto weapon = ReadEquippedProfileWeapon();
		if (!weapon) {
			if (g_equippedProfileWeapon) {
				g_equippedProfileWeapon.reset();
				PublishProfiles();
			}
			auto* player = RuntimeAccess::GetPlayerCharacter();
			if (player && GetSettings().powerArmorOnly && !RE::PowerArmor::ActorInPowerArmor(*player) &&
				ActivateLoadedProfile({}, Settings{})) {
				SetStatus("Power armor is required; mod is inactive.");
			}
			return;
		}
		const bool weaponChanged = !g_equippedProfileWeapon || !SameWeaponSnapshot(*weapon, *g_equippedProfileWeapon);
		if (!a_force && !weaponChanged) {
			return;
		}
		logger::debug("Evaluating weapon profile for {} 0x{:06X}, {} attachments",
			weapon->weapon.plugin, weapon->weapon.localId, weapon->attachments.size());
		g_equippedProfileWeapon = std::move(weapon);
		std::vector<ProfileCandidate> profiles;
		if (!ReadLayerCandidates(profiles)) {
			return;
		}
		const auto winners = WinningProfileLayers(profiles, *g_equippedProfileWeapon);
		const auto update = SelectProfileUpdate(winners, GetActiveProfile(), GetSettings().layer, weaponChanged);
		if (update.action == ProfileUpdateAction::kActivate) {
			LoadProfileByName(update.name);
		} else if (update.action == ProfileUpdateAction::kDefaults) {
			if (ActivateLoadedProfile({}, Settings{})) {
				SetStatus("No profile matches; mod is inactive.");
			}
		} else {
			PublishProfiles();
		}
	}

	void ProcessWeaponEvents()
	{
		if (g_gameSessionActive.load() && g_weaponRefreshPending.exchange(false)) {
			BindInventoryEvents();
			UpdateWeaponProfile();
		}
	}

	void RunCommand(const Commands::Scan&)
	{
		ScanNodes();
	}

	void RunCommand(const Commands::Select& a_command)
	{
		SelectNode(a_command.index);
	}

	void RunCommand(const Commands::Apply& a_command)
	{
		if (AnglesInRange(a_command.angles)) {
			ApplyTest(a_command.angles);
		} else {
			SetStatus("Enter pitch, yaw, and roll from -180 to 180 degrees.");
		}
	}

	void RunCommand(const Commands::InsertHelper& a_command)
	{
		if (AnglesInRange(a_command.angles)) {
			ApplyToChestHelper(a_command.angles);
		} else {
			SetStatus("Enter pitch, yaw, and roll from -180 to 180 degrees.");
		}
	}

	void RunCommand(const Commands::Restore&)
	{
		RestoreTest();
		SetStatus("Test rotation restored where possible; the helper remains as an identity pass-through.");
		PublishNodes();
	}

	void RunCommand(const Commands::UpdateSettings& a_command)
	{
		if (a_command.sourceGeneration == g_profileGeneration &&
			SameProfileName(a_command.sourceProfile, g_editProfile)) {
			if (IsActiveProfile(g_editProfile)) {
				Settings applied = a_command.settings;
				applied.layer = GetSettings().layer;
				applied.priority = GetSettings().priority;
				applied.weaponRules = GetSettings().weaponRules;
				applied.powerArmorOnly = GetSettings().powerArmorOnly;
				ApplySettings(applied);
			}
		} else {
			SetStatus("Profile changed before the edit was applied; edit the active profile again.");
		}
	}

	void RunCommand(const Commands::LoadProfile& a_command)
	{
		UpdateWeaponProfile(true);
		std::vector<ProfileCandidate> profiles;
		if (!ReadLayerCandidates(profiles)) {
			return;
		}
		const auto winners = g_equippedProfileWeapon ?
			WinningProfileLayers(profiles, *g_equippedProfileWeapon) : std::vector<ProfileCandidate>{};
		const auto selected = std::find_if(winners.begin(), winners.end(), [&](const auto& candidate) {
			return SameProfileName(candidate.name, a_command.name);
		});
		if (selected != winners.end()) {
			if (IsActiveProfile(a_command.name)) {
				EditProfileByName(a_command.name);
			} else {
				LoadProfileByName(a_command.name);
			}
		} else {
			EditProfileByName(a_command.name);
		}
	}

	void RunCommand(const Commands::CycleProfile&)
	{
		UpdateWeaponProfile(true);
		CycleProfile();
	}

	void RunCommand(const Commands::AdjustZoom& a_command)
	{
		StartZoomRepeat(a_command);
	}

	void RunCommand(const Commands::FillCameraOffset&)
	{
		RE::NiPoint3 offset{};
		if (!ReadEquippedCameraOffset(offset)) {
			SetStatus("The equipped weapon has no zoom data to copy a camera offset from.");
			return;
		}
		g_uiSettings.offsetX = offset.x;
		g_uiSettings.offsetY = offset.y;
		g_uiSettings.offsetZ = offset.z;
		SetStatus("Camera offset fields filled from the equipped weapon's zoom data.");
	}

	void RunCommand(const Commands::RefreshFormCatalog&)
	{
		auto catalog = std::make_shared<const std::vector<SearchableProfileForm>>(ReadProfileFormCatalog());
		if (catalog->empty()) {
			SetStatus("Could not read game records. Open settings after loading a game and retry.");
			logger::error("Cannot build weapon rule catalog: no game records available");
		}
		std::lock_guard lock{ g_uiMutex };
		g_uiFormCatalog = std::move(catalog);
	}

	bool CheckNewProfileName(const std::string& a_name)
	{
		if (ValidProfileName(a_name)) {
			return true;
		}
		SetStatus("Profile names may use letters, digits, spaces and common punctuation (up to 64 characters).");
		return false;
	}

	void CreateNamedProfile(const std::string& a_name, const Settings& a_settings)
	{
		if (!ValidSettings(a_settings)) {
			SetStatus("Settings are invalid for the current weapon; profile was not created.");
		} else if (CreateProfile(a_name, a_settings)) {
			if (GetActiveProfile().empty()) {
				if (!ActivateLoadedProfile(a_name, a_settings)) {
					SetStatus("Profile was created, but could not be activated. Check the log.");
					PublishProfiles();
					return;
				}
			} else {
				EditProfileByName(a_name);
			}
			SetStatus("Created profile '" + a_name + "'.");
			PublishProfiles();
		} else {
			SetStatus("Could not create profile '" + a_name + "'. Use a unique name and check the log.");
		}
	}

	void RunCommand(const Commands::CreateProfile& a_command)
	{
		if (CheckNewProfileName(a_command.name)) {
			CreateNamedProfile(a_command.name, Settings{});
		}
	}

	void RunCommand(const Commands::CreateWeaponProfile& a_command)
	{
		if (!CheckNewProfileName(a_command.name)) {
			return;
		}
		const auto weapon = ReadEquippedProfileWeapon();
		RE::NiPoint3 cameraOffset{};
		if (!weapon || !ReadEquippedCameraOffset(cameraOffset)) {
			// Fall back to a plain profile when no weapon with zoom data is equipped.
			CreateNamedProfile(a_command.name, Settings{});
			return;
		}
		Settings seeded;
		seeded.absoluteOffset = true;
		seeded.offsetX = cameraOffset.x;
		seeded.offsetY = cameraOffset.y;
		seeded.offsetZ = cameraOffset.z;
		seeded.weaponRules = { { weapon->weapon, {}, {} } };
		if (!ValidSettings(seeded)) {
			SetStatus("Seeded settings are invalid for the current weapon; profile was not created.");
			return;
		}
		if (!CreateProfile(a_command.name, seeded)) {
			SetStatus("Could not create profile '" + a_command.name + "'. Use a unique name and check the log.");
			return;
		}
		// Force-activate once, ignoring layer and priority.
		if (!ActivateLoadedProfile(a_command.name, seeded)) {
			SetStatus("Profile was created, but could not be activated. Check the log.");
			PublishProfiles();
			return;
		}
		SetStatus("Created profile '" + a_command.name + "' for the equipped weapon and activated it.");
		PublishProfiles();
	}

	void RunCommand(const Commands::DuplicateProfile& a_command)
	{
		if (!CheckNewProfileName(a_command.name)) {
			return;
		}
		if (a_command.sourceGeneration != g_profileGeneration ||
			!SameProfileName(a_command.sourceProfile, g_editProfile)) {
			SetStatus("Profile changed before duplication; try again.");
		} else {
			CreateNamedProfile(a_command.name, a_command.settings);
		}
	}

	void RunCommand(const Commands::SaveProfile& a_command)
	{
		Settings savedSettings;
		if (a_command.sourceGeneration != g_profileGeneration ||
			!SameProfileName(a_command.sourceProfile, g_editProfile)) {
			SetStatus("Profile changed before saving; try again.");
		} else if (!ValidSettings(a_command.settings) ||
			(IsActiveProfile(a_command.name) && !CanApplyZoomSettings(a_command.settings))) {
			SetStatus("Settings are invalid for the current weapon; profile was not saved.");
		} else if (!LoadProfile(a_command.name, savedSettings)) {
			SetStatus("Could not read profile before saving. Check the log.");
		} else if (SaveProfile(a_command.name, a_command.settings)) {
			if (IsActiveProfile(a_command.name)) {
				ApplySettings(a_command.settings);
			} else if (!a_command.settings.rememberZoomLevel) {
				ForgetProfileZoom(a_command.name);
			}
			PublishProfiles();
			SetStatus("Saved profile '" + ProfileDisplayName(a_command.name) + "'.");
			UpdateWeaponProfile(true);
		} else {
			SetStatus("Could not save profile '" + ProfileDisplayName(a_command.name) + "'. Check the log.");
		}
	}

	void RunCommand(const Commands::DeleteProfile& a_command)
	{
		bool switchedFromDeleted = false;
		if (IsActiveProfile(a_command.name)) {
			std::vector<ProfileCandidate> profiles;
			if (!ReadLayerCandidates(profiles)) {
				return;
			}
			profiles.erase(std::remove_if(profiles.begin(), profiles.end(), [&](const auto& candidate) {
				return SameProfileName(candidate.name, a_command.name);
			}), profiles.end());
			const auto winners = g_equippedProfileWeapon ?
				WinningProfileLayers(profiles, *g_equippedProfileWeapon) : std::vector<ProfileCandidate>{};
			const bool switched = winners.empty() ?
				ActivateLoadedProfile({}, Settings{}) : LoadProfileByName(winners.front().name);
			if (!switched) {
				SetStatus("Could not switch profiles; profile was not deleted. Check the log.");
				return;
			}
			switchedFromDeleted = true;
		}
		if (DeleteProfile(a_command.name)) {
			ForgetProfileZoom(a_command.name);
			if (SameProfileName(g_editProfile, a_command.name)) {
				EditProfileByName(GetActiveProfile());
			}
			SetStatus("Deleted profile '" + a_command.name + "'.");
		} else {
			SetStatus(switchedFromDeleted ?
				"Could not delete profile; the active profile was changed. Check the log." :
				"Could not delete profile '" + a_command.name + "'. Check the log.");
		}
		PublishProfiles();
	}

	void ProcessPendingCommands()
	{
		if (!g_hasPendingCommands.exchange(false)) {
			return;
		}
		std::vector<Command> commands;
		{
			std::lock_guard lock{ g_uiMutex };
			commands.swap(g_commands);
		}
		for (const auto& command : commands) {
			std::visit([](const auto& a_typedCommand) { RunCommand(a_typedCommand); }, command);
		}
	}

}

namespace ReFinedZoom::PluginUI
{
	using namespace Detail;

	void RegisterWeaponEvents()
	{
		if (auto* manager = RE::ActorEquipManager::GetSingleton()) {
			manager->RegisterSink(&g_weaponEventSink);
		} else {
			logger::error("Cannot subscribe to equipment changes: equip manager is unavailable");
		}
		if (auto* furniture = RE::TESFurnitureEvent::GetEventSource()) {
			furniture->RegisterSink(&g_weaponEventSink);
		} else {
			logger::error("Cannot subscribe to player furniture events for power armor matching");
		}
		if (auto* ui = RE::UI::GetSingleton()) {
			ui->RegisterSink<RE::MenuOpenCloseEvent>(&g_weaponEventSink);
		} else {
			logger::error("Cannot subscribe to workbench and loading menu events: UI is unavailable");
		}
	}

	void GameLoaded(bool a_reloadProfiles)
	{
		if (a_reloadProfiles) {
			LoadSettings();
			++g_profileGeneration;
			g_editProfile = GetActiveProfile();
			PublishProfiles(true);
			if (!ProfileCacheReady()) {
				SetStatus("Could not refresh the profile cache. Fix the profile files and reload the save; check the log.");
			}
		}
		g_gameSessionActive = true;
		BindInventoryEvents();
		RequestWeaponRefresh();
	}

}
