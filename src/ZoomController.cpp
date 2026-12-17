#include "ZoomController.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>

#include "CameraOffset.h"
#include "PluginUI.h"
#include "RuntimeAccess.h"
#include "Settings.h"

namespace ReFinedZoom
{
	namespace
	{
		constexpr std::uint32_t kMaxAimSnapshots = 16;
		constexpr std::int32_t kMouseWheelUp = 0x800;
		constexpr std::int32_t kMouseWheelDown = 0x900;
		constexpr float kPi = 3.14159265358979323846F;
		constexpr float kRadiansToDegrees = 180.0F / kPi;
		constexpr float kFovComparisonTolerance = 0.001F;

		struct EquippedWeapon
		{
			RE::TESForm* form{ nullptr };
			RE::TESObjectWEAP::InstanceData* instanceData{ nullptr };
		};

		struct ZoomState
		{
			bool aiming{ false };
			bool zooming{ false };
			std::uint32_t weaponFormID{ 0 };
			RE::BGSZoomData* zoomData{ nullptr };
			float originalMultiplier{ 0.0F };
			float currentMultiplier{ 0.0F };
			float minimumMultiplier{ 0.0F };
			float maximumMultiplier{ 0.0F };
			float originalModelFov{ 0.0F };
			float lastModelFov{ 0.0F };
			float modelFovExitStartAdjust{ 0.0F };
			bool modelFovBaselineCaptured{ false };
			bool modelFovAdjusted{ false };
			bool modelFovScopeActive{ false };
			bool modelFovScopeEntered{ false };
			bool modelFovExiting{ false };
			bool modelFovZoomTransition{ false };
			bool modelFovPendingRestore{ false };
			bool adjustObserved{ false };
			float lastObservedAdjust{ 0.0F };
			float adjustVelocity{ 0.0F };
			std::chrono::steady_clock::time_point lastObservedTime{};
		};

		ZoomState g_zoomState;
		CameraOffset g_cameraOffset;
		AimPoseTransition g_poseTransition;
		bool g_poseActive{ false };
		float g_poseDuration{ 0.0F };
		ProfileZoomMemory g_profileZoomMemory;
		bool g_nodeDebugInputHandlerInstalled{ false };
		RE::PlayerInputHandler* g_updateHandler{ nullptr };
		std::uint32_t g_aimSnapshotCount{ 0 };
		bool g_snapshotLimitWarningLogged{ false };
		bool g_wasSighted{ false };
		bool g_wasSeeThroughScopesEnabled{ true };

		using AnimationEventSink = RE::BSTEventSink<RE::BSAnimationGraphEvent>;
		using AnimationEventHandler = RE::BSEventNotifyControl (*)(
			AnimationEventSink*, const RE::BSAnimationGraphEvent&,
			RE::BSTEventSource<RE::BSAnimationGraphEvent>*);

		std::atomic<AnimationEventHandler> g_originalAnimationEventHandler{ nullptr };
		std::atomic<bool> g_sightedStateEntered{ false };
		bool g_animationEventHookAttempted{ false };
		bool g_animationEventHookUnavailableLogged{ false };

		RE::BSEventNotifyControl OnPlayerAnimationEvent(
			AnimationEventSink* a_sink, const RE::BSAnimationGraphEvent& a_event,
			RE::BSTEventSource<RE::BSAnimationGraphEvent>* a_source)
		{
			if (spdlog::should_log(spdlog::level::debug)) {
				logger::debug("Player animation event: holder=0x{:X}, tag='{}', payload='{}'",
					a_event.holderID, a_event.tag.c_str(), a_event.payload.c_str());
			}
			const bool sightedStateEntered = a_event.tag == "sightedStateEnter"sv;
			const auto result = g_originalAnimationEventHandler.load()(a_sink, a_event, a_source);
			if (sightedStateEntered) {
				g_sightedStateEntered.store(true);
			}
			return result;
		}

		void InstallAnimationEventHook()
		{
			if (g_animationEventHookAttempted) {
				return;
			}
			auto* player = RuntimeAccess::GetPlayerCharacter();
			if (!player) {
				if (!g_animationEventHookUnavailableLogged) {
					logger::warn("Cannot monitor player animation events yet: player is unavailable");
					g_animationEventHookUnavailableLogged = true;
				}
				return;
			}
			auto* sink = static_cast<AnimationEventSink*>(player);
			auto* vtable = *reinterpret_cast<std::uintptr_t**>(sink);
			const auto original = reinterpret_cast<AnimationEventHandler>(vtable[1]);
			if (!original) {
				if (!g_animationEventHookUnavailableLogged) {
					logger::error("Cannot monitor player animation events: event handler is unavailable");
					g_animationEventHookUnavailableLogged = true;
				}
				return;
			}
			g_originalAnimationEventHandler.store(original);
			g_animationEventHookAttempted = true;
			const auto handler = reinterpret_cast<std::uintptr_t>(&OnPlayerAnimationEvent);
			if (!REL::WriteSafeData(&vtable[1], handler)) {
				logger::error("Cannot install player animation event hook or restore vtable protection");
				return;
			}
			logger::info("Player animation event hook installed; events are logged at debug level");
		}

		std::optional<std::uint32_t> ReserveAimSnapshot()
		{
			if (g_aimSnapshotCount < kMaxAimSnapshots) {
				return ++g_aimSnapshotCount;
			}

			if (!g_snapshotLimitWarningLogged) {
				g_snapshotLimitWarningLogged = true;
				logger::warn("Aim snapshot limit reached; restart Fallout 4 to collect more snapshots");
				spdlog::default_logger()->flush();
			}
			return std::nullopt;
		}

		float CalculateFovAdjustForZoom(float a_worldFov, float a_zoomMultiplier)
		{
			const float halfFovRadians = a_worldFov * (kPi / 360.0F);
			return 2.0F * std::atan(std::tan(halfFovRadians) / a_zoomMultiplier) *
					kRadiansToDegrees -
				a_worldFov;
		}

		bool WithinFovError(float a_target, float a_value)
		{
			return a_value == a_target ||
				std::abs(a_value - a_target) < kFovComparisonTolerance * std::abs(a_target);
		}

		bool RestoreModelFov()
		{
			if (!g_zoomState.modelFovAdjusted || !g_zoomState.modelFovBaselineCaptured) {
				return true;
			}
			auto* playerCamera = RuntimeAccess::GetPlayerCamera();
			return RestoreOwnedModelFov(g_zoomState.modelFovAdjusted, g_zoomState.modelFovBaselineCaptured,
				g_zoomState.originalModelFov, g_zoomState.lastModelFov,
				playerCamera ? &playerCamera->firstPersonFOV : nullptr, kFovComparisonTolerance);
		}

		void ClearModelFovState()
		{
			g_zoomState.originalModelFov = 0.0F;
			g_zoomState.lastModelFov = 0.0F;
			g_zoomState.modelFovExitStartAdjust = 0.0F;
			g_zoomState.modelFovBaselineCaptured = false;
			g_zoomState.modelFovAdjusted = false;
			g_zoomState.modelFovScopeActive = false;
			g_zoomState.modelFovScopeEntered = false;
			g_zoomState.modelFovExiting = false;
			g_zoomState.modelFovZoomTransition = false;
			g_zoomState.modelFovPendingRestore = false;
			g_zoomState.adjustObserved = false;
			g_zoomState.lastObservedAdjust = 0.0F;
			g_zoomState.adjustVelocity = 0.0F;
			g_zoomState.lastObservedTime = {};
		}

		EquippedWeapon GetEquippedWeapon()
		{
			auto* player = RuntimeAccess::GetPlayerCharacter();
			auto* process = player ? player->currentProcess : nullptr;
			auto* middleHigh = process ? process->middleHigh : nullptr;
			if (!middleHigh || middleHigh->equippedItems.empty()) {
				return {};
			}

			const auto& item = middleHigh->equippedItems[0].item;
			if (!item.object || !item.object->Is(RE::ENUM_FORM_ID::kWEAP)) {
				return {};
			}

			return {
				item.object,
				static_cast<RE::TESObjectWEAP::InstanceData*>(item.instanceData.get())
			};
		}

		AimPose SettingsPose()
		{
			const auto& settings = GetSettings();
			return { settings.offsetX, settings.offsetY, settings.offsetZ,
				settings.pitch, settings.yaw, settings.roll };
		}

		void RestoreCameraOffset()
		{
			if (!g_cameraOffset.HasData()) {
				return;
			}
			const auto weapon = GetEquippedWeapon();
			g_cameraOffset.Restore(weapon.instanceData ? weapon.instanceData->zoomData : nullptr);
		}

		bool IsAiming()
		{
			auto* playerCamera = RuntimeAccess::GetPlayerCamera();
			if (!playerCamera) {
				return false;
			}

			// Bind by reference: GetState() copies the smart pointer, paying a
			// refcount pair every frame for no benefit here.
			const auto& ironSightsState = playerCamera->cameraStates[RE::CameraStates::kIronSights];
			const auto* camera = ironSightsState ? ironSightsState->camera : nullptr;
			return camera && camera->enabled;
		}

		// The camera's enabled flag can outlive aiming; the gun state tracks the actual sighted pose.
		bool IsPlayerSighted()
		{
			const auto* player = RuntimeAccess::GetPlayerCharacter();
			if (!player) {
				return false;
			}
			const auto state = player->gunState;
			return state == RE::GUN_STATE::kSighted || state == RE::GUN_STATE::kFireSighted;
		}

		void SendSeeThroughScopesEvent(bool a_restore)
		{
			auto* player = RuntimeAccess::GetPlayerCharacter();
			auto* gameVM = RE::GameVM::GetSingleton();
			const auto vm = gameVM ? gameVM->GetVM() : nullptr;
			if (!player || !vm) {
				logger::error("Cannot update See Through Scopes: player or Papyrus VM is unavailable");
				return;
			}

			auto& handles = vm->GetObjectHandlePolicy();
			const auto handle = handles.GetHandleForObject(RE::BSScript::GetVMTypeID<RE::Actor>(), player);
			if (handle == handles.EmptyHandle()) {
				logger::error("Cannot update See Through Scopes: player Papyrus handle is unavailable");
				return;
			}

			RE::BSTSmartPointer<RE::BSScript::Object> actor;
			if (!vm->FindBoundObject(handle, "Actor", false, actor, false) || !actor) {
				if (!vm->CreateObject("Actor", actor) || !actor) {
					logger::error("Cannot update See Through Scopes: player Papyrus object is unavailable");
					return;
				}
				vm->GetObjectBindPolicy().BindObject(actor, handle);
			}

			const RE::BSFixedString eventName{ a_restore ? "sightedStateEnter" :
					(RE::PowerArmor::ActorInPowerArmor(*player) ?
						"PowerFirstPersonInitialized" : "FirstPersonInitialized") };
			if (!vm->DispatchMethodCall(handle, "Actor", "PlaySubGraphAnimation",
					RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>{}, eventName)) {
				logger::error("Cannot update See Through Scopes: Papyrus rejected {}", eventName.c_str());
				return;
			}
			logger::debug("Queued See Through Scopes {}: {}", a_restore ? "restore" : "prevention", eventName.c_str());
		}

		void UpdateSeeThroughScopes(bool a_sighted)
		{
			const bool sightedStateEntered = g_sightedStateEntered.exchange(false);
			if (a_sighted != g_wasSighted) {
				logger::debug("Player sighted={}, See Through Scopes enabled={}",
					a_sighted, GetSettings().seeThroughScopes);
			}
			switch (GetSeeThroughScopesAction(a_sighted, GetSettings().seeThroughScopes,
				g_wasSighted, g_wasSeeThroughScopesEnabled, sightedStateEntered)) {
			case SeeThroughScopesAction::kPrevent:
				if (sightedStateEntered) {
					logger::debug("Reapplying See Through Scopes prevention after sightedStateEnter");
				}
				SendSeeThroughScopesEvent(false);
				break;
			case SeeThroughScopesAction::kRestore:
				SendSeeThroughScopesEvent(true);
				break;
			case SeeThroughScopesAction::kNone:
				break;
			}
		}

		void LogAimSnapshot(
			std::uint32_t a_snapshotNumber,
			const EquippedWeapon& a_weapon)
		{
			logger::debug("ReFined Zoom aiming snapshot {} (zoom multiplier may be adjusted)", a_snapshotNumber);

			if (!a_weapon.form) {
				logger::debug("Equipped gun: none");
				spdlog::default_logger()->flush();
				return;
			}

			logger::debug("Equipped gun: formID=0x{:08X}", a_weapon.form->GetFormID());
			if (!a_weapon.instanceData) {
				logger::warn("Aiming snapshot: weapon instance data is unavailable");
				spdlog::default_logger()->flush();
				return;
			}

			auto* zoomData = a_weapon.instanceData->zoomData;
			auto* rangedData = a_weapon.instanceData->rangedData;
			if (zoomData) {
				logger::debug(
					"Zoom data: formID=0x{:08X}, multiplier={:.4f}, overlay={}, "
					"isModFormID={}, cameraOffset=({:.3f}, {:.3f}, {:.3f})",
					zoomData->GetFormID(),
					zoomData->zoomData.fovMult,
					zoomData->zoomData.overlay,
					zoomData->zoomData.isModFormID,
					zoomData->zoomData.cameraOffset.x,
					zoomData->zoomData.cameraOffset.y,
					zoomData->zoomData.cameraOffset.z);
			} else {
				logger::debug("Zoom data: none");
			}

			if (rangedData) {
				logger::debug("Sighted transition: {:.4f} seconds", rangedData->sightedTransitionSeconds);
			} else {
				logger::debug("Ranged data: none");
			}

			spdlog::default_logger()->flush();
		}

		void EndAiming()
		{
			if (g_zoomState.aiming) {
				PluginUI::CancelZoomRepeats();
				g_poseTransition.SetTarget({}, AimPoseTime(), g_poseDuration);
			}
			if (g_zoomState.zooming && g_zoomState.zoomData) {
				g_zoomState.zoomData->zoomData.fovMult = g_zoomState.originalMultiplier;
				logger::debug(
					"Restored weapon 0x{:08X} zoom multiplier to {:.4f}",
					g_zoomState.weaponFormID,
					g_zoomState.originalMultiplier);
			}
			if (g_zoomState.modelFovAdjusted && g_zoomState.modelFovScopeActive) {
				if (auto* playerCamera = RuntimeAccess::GetPlayerCamera();
					playerCamera && playerCamera->fovAdjustCurrent != 0.0F) {
					g_zoomState.aiming = false;
					g_zoomState.zooming = false;
					g_zoomState.zoomData = nullptr;
					g_zoomState.modelFovPendingRestore = true;
					g_zoomState.modelFovExiting = true;
					g_zoomState.modelFovExitStartAdjust = playerCamera->fovAdjustCurrent;
					return;
				}
			}
			RestoreModelFov();
			g_zoomState = {};
		}

		void BeginAiming(const EquippedWeapon& a_weapon)
		{
			if (g_zoomState.modelFovPendingRestore) {
				RestoreModelFov();
				g_zoomState = {};
			}
			g_zoomState.aiming = true;
			g_poseDuration = 0.0F;
			if (a_weapon.instanceData && a_weapon.instanceData->rangedData) {
				const float duration = a_weapon.instanceData->rangedData->sightedTransitionSeconds;
				if (std::isfinite(duration) && duration >= 0.0F) {
					g_poseDuration = duration;
				} else {
					logger::warn("Invalid sighted transition time {}; applying aim offsets immediately", duration);
				}
			} else {
				logger::warn("Sighted transition time unavailable; applying aim offsets immediately");
			}
			g_poseActive = true;
			g_poseTransition.SetTarget(SettingsPose(), AimPoseTime(), g_poseDuration);
			if (a_weapon.form) {
				g_zoomState.weaponFormID = a_weapon.form->GetFormID();
			}

			if (spdlog::should_log(spdlog::level::debug)) {
				if (const auto snapshotNumber = ReserveAimSnapshot()) {
					LogAimSnapshot(*snapshotNumber, a_weapon);
				}
			}

			if (!a_weapon.instanceData || !a_weapon.instanceData->zoomData) {
				RestoreCameraOffset();
				logger::info("Scroll zoom unavailable: equipped weapon has no zoom data");
				spdlog::default_logger()->flush();
				return;
			}

			auto* zoomData = a_weapon.instanceData->zoomData;
			if (g_cameraOffset.HasData() && !g_cameraOffset.Matches(zoomData)) {
				RestoreCameraOffset();
			}
			const float originalMultiplier = zoomData->zoomData.fovMult;
			float minimum = 0.0F;
			float maximum = 0.0F;
			if (!CalculateZoomBounds(originalMultiplier, GetSettings(), minimum, maximum)) {
				RestoreCameraOffset();
				logger::error("Scroll zoom unavailable: invalid multiplier {:.4f} or configured bounds", originalMultiplier);
				return;
			}

			if (!g_cameraOffset.HasData()) {
				g_cameraOffset.Capture(zoomData);
			}
			g_zoomState.zoomData = zoomData;
			g_zoomState.originalMultiplier = originalMultiplier;
			g_zoomState.currentMultiplier = originalMultiplier;
			g_zoomState.zooming = true;
			RefreshZoomSettings(true);

			if (auto* playerCamera = RuntimeAccess::GetPlayerCamera();
				playerCamera && std::isfinite(playerCamera->firstPersonFOV)) {
				g_zoomState.originalModelFov = playerCamera->firstPersonFOV;
				g_zoomState.lastModelFov = playerCamera->firstPersonFOV;
				g_zoomState.modelFovBaselineCaptured = true;
			}

			zoomData->zoomData.fovMult = g_zoomState.currentMultiplier;
			logger::debug(
				"Scroll zoom active: multiplier {:.4f} (range {:.4f}..{:.4f})",
				g_zoomState.currentMultiplier,
				g_zoomState.minimumMultiplier,
				g_zoomState.maximumMultiplier);
			spdlog::default_logger()->flush();
		}

		void UpdateModelFov()
		{
			if (!GetSettings().staticOptics) {
				if (RestoreModelFov()) {
					if (g_zoomState.modelFovPendingRestore) {
						g_zoomState = {};
					} else {
						ClearModelFovState();
					}
				}
				return;
			}
			if ((!g_zoomState.zooming || !g_zoomState.zoomData) &&
				!g_zoomState.modelFovPendingRestore) {
				return;
			}

			auto* playerCamera = RuntimeAccess::GetPlayerCamera();
			if (!playerCamera ||
				!std::isfinite(playerCamera->worldFOV) ||
				playerCamera->worldFOV <= 0.0F ||
				playerCamera->worldFOV >= 180.0F ||
				!std::isfinite(playerCamera->fovAdjustCurrent) ||
				!std::isfinite(playerCamera->fovAdjustTarget)) {
				return;
			}

			if (!g_zoomState.modelFovBaselineCaptured) {
				if (!std::isfinite(playerCamera->firstPersonFOV)) {
					return;
				}
				g_zoomState.originalModelFov = playerCamera->firstPersonFOV;
				g_zoomState.lastModelFov = playerCamera->firstPersonFOV;
				g_zoomState.modelFovBaselineCaptured = true;
			} else if (std::abs(playerCamera->firstPersonFOV - g_zoomState.lastModelFov) >
					kFovComparisonTolerance) {
				g_zoomState.originalModelFov = playerCamera->firstPersonFOV;
			}

			const float currentAdjust = playerCamera->fovAdjustCurrent;
			const float targetAdjust = playerCamera->fovAdjustTarget;

			// Per-frame change of the game's FOV adjustment; ignore extra calls within one frame
			// (e.g. from the wheel handler) so they don't zero the velocity.
			const auto now = std::chrono::steady_clock::now();
			if (!g_zoomState.adjustObserved) {
				g_zoomState.adjustObserved = true;
				g_zoomState.adjustVelocity = 0.0F;
				g_zoomState.lastObservedAdjust = currentAdjust;
				g_zoomState.lastObservedTime = now;
			} else if (now - g_zoomState.lastObservedTime > std::chrono::milliseconds(2)) {
				g_zoomState.adjustVelocity = currentAdjust - g_zoomState.lastObservedAdjust;
				g_zoomState.lastObservedAdjust = currentAdjust;
				g_zoomState.lastObservedTime = now;
			}
			float scopeFraction = 0.0F;
			float nextAdjust = currentAdjust;

			if (targetAdjust != 0.0F) {
				g_zoomState.modelFovScopeActive = true;
				g_zoomState.modelFovExiting = false;
				if (g_zoomState.modelFovScopeEntered) {
					scopeFraction = 1.0F;
					if (g_zoomState.modelFovZoomTransition) {
						const float zoomTargetAdjust = CalculateFovAdjustForZoom(
							playerCamera->worldFOV,
							g_zoomState.currentMultiplier);
						// The game animates the world FOV toward the new zoom over the weapon's
						// sight transition time. Follow it, predicting one frame ahead because this
						// runs before the camera update, instead of snapping to the final value.
						nextAdjust = std::clamp(
							currentAdjust + g_zoomState.adjustVelocity,
							std::min(currentAdjust, zoomTargetAdjust),
							std::max(currentAdjust, zoomTargetAdjust));
						if (WithinFovError(zoomTargetAdjust, currentAdjust)) {
							g_zoomState.modelFovZoomTransition = false;
						}
					}
				} else if (WithinFovError(targetAdjust, currentAdjust)) {
					g_zoomState.modelFovScopeEntered = true;
					scopeFraction = 1.0F;
				} else {
					scopeFraction = std::clamp(currentAdjust / targetAdjust, 0.0F, 1.0F);
				}
			} else if (g_zoomState.modelFovScopeActive && currentAdjust != 0.0F) {
				if (!g_zoomState.modelFovExiting) {
					g_zoomState.modelFovExitStartAdjust = currentAdjust;
					g_zoomState.modelFovExiting = true;
				}
				if (g_zoomState.modelFovExitStartAdjust != 0.0F) {
					scopeFraction = std::clamp(
						currentAdjust / g_zoomState.modelFovExitStartAdjust, 0.0F, 1.0F);
				}
			} else {
				g_zoomState.modelFovScopeActive = false;
				g_zoomState.modelFovScopeEntered = false;
				g_zoomState.modelFovExiting = false;
				g_zoomState.modelFovZoomTransition = false;
			}

			const float baseFovAdjust = CalculateFovAdjustForZoom(
				playerCamera->worldFOV,
				g_zoomState.originalMultiplier);
			const float adjustedModelFov = g_zoomState.originalModelFov -
				(nextAdjust - baseFovAdjust);
			const float modelFov = g_zoomState.originalModelFov * (1.0F - scopeFraction) +
				adjustedModelFov * scopeFraction;
			if (std::isfinite(modelFov)) {
				playerCamera->firstPersonFOV = modelFov;
				g_zoomState.lastModelFov = modelFov;
				g_zoomState.modelFovAdjusted = scopeFraction > 0.0F;
				if (g_zoomState.modelFovPendingRestore && targetAdjust == 0.0F &&
					currentAdjust == 0.0F) {
					g_zoomState = {};
				}
			}
		}

		void UpdateAiming(bool a_sighted)
		{
			if (!IsAiming() || !a_sighted) {
				if (g_zoomState.aiming) {
					EndAiming();
				}
				return;
			}

			const auto weapon = GetEquippedWeapon();
			const auto weaponFormID = weapon.form ? weapon.form->GetFormID() : 0;
			const auto* currentZoomData = weapon.instanceData ? weapon.instanceData->zoomData : nullptr;
			if (g_zoomState.aiming &&
				g_zoomState.weaponFormID == weaponFormID &&
				(!g_zoomState.zooming || g_zoomState.zoomData == currentZoomData)) {
				return;
			}

			if (g_zoomState.aiming) {
				EndAiming();
			}
			BeginAiming(weapon);
		}

		void UpdateCameraOffset(const AimPose& a_pose, bool a_force = false)
		{
			if (!g_cameraOffset.HasData()) {
				return;
			}
			const auto weapon = GetEquippedWeapon();
			auto* equipped = weapon.instanceData ? weapon.instanceData->zoomData : nullptr;
			if (!equipped || !g_cameraOffset.Matches(equipped)) {
				RestoreCameraOffset();
				return;
			}
			g_cameraOffset.Update(equipped, a_pose, g_zoomState.aiming, a_force, GetSettings().absoluteOffset);
		}

		void AdjustZoom(bool a_zoomOut)
		{
			if (!g_zoomState.zooming || !g_zoomState.zoomData) {
				return;
			}

			const float delta = a_zoomOut ? -GetSettings().zoomStep : GetSettings().zoomStep;
			const float nextMultiplier = std::clamp(
				g_zoomState.currentMultiplier + delta,
				g_zoomState.minimumMultiplier,
				g_zoomState.maximumMultiplier);
			if (nextMultiplier == g_zoomState.currentMultiplier) {
				return;
			}

			g_zoomState.currentMultiplier = nextMultiplier;
			g_profileZoomMemory.Remember(GetActiveProfile(), nextMultiplier, GetSettings().rememberZoomLevel);
			g_zoomState.zoomData->zoomData.fovMult = nextMultiplier;
			g_zoomState.modelFovZoomTransition = true;
			logger::debug(
				"Weapon 0x{:08X}: zoom multiplier={:.4f}",
				g_zoomState.weaponFormID,
				nextMultiplier);
			spdlog::default_logger()->flush();
		}

		class ZoomUpdateHandler final :
			public RE::PlayerInputHandler
		{
		public:
			explicit ZoomUpdateHandler(RE::PlayerControlsData& a_data) :
				PlayerInputHandler(a_data)
			{}

			void PerFrameUpdate() override
			{
				InstallAnimationEventHook();
				PluginUI::ProcessPending();
				// Skip zoom/STS processing when no profile is active (compatibility mode).
				// The mod's code still runs for UI and profile management, but we don't
				// modify camera, FOV, or STS behavior.
				if (GetActiveProfile().empty()) {
					return;
				}
				const bool sighted = IsPlayerSighted();
				UpdateAiming(sighted);
				PluginUI::UpdateZoomRepeats();
				const bool poseActive = g_poseActive;
				const auto now = poseActive ? AimPoseTime() : 0.0;
				const auto pose = poseActive ? g_poseTransition.Current(now) : AimPose{};
				if (poseActive) {
					UpdateCameraOffset(pose);
					if (!g_zoomState.aiming && g_poseTransition.Finished(now)) {
						RestoreCameraOffset();
						g_poseActive = false;
					}
				}
				UpdateSeeThroughScopes(sighted);
				PluginUI::UpdateRotation(g_poseActive, pose);
				UpdateModelFov();
			}
		};

		class WheelInputHandler final :
			public RE::BSInputEventUser
		{
		public:
			bool ShouldHandleEvent(const RE::InputEvent* a_event) override
			{
				return a_event &&
					a_event->eventType == RE::INPUT_EVENT_TYPE::kButton;
			}

			void OnButtonEvent(const RE::ButtonEvent* a_event) override
			{
				if (!a_event || !a_event->QJustPressed()) {
					return;
				}

				if (*a_event->device == RE::INPUT_DEVICE::kMouse &&
					(a_event->idCode == kMouseWheelUp || a_event->idCode == kMouseWheelDown)) {
					HandleZoomStep(a_event->idCode == kMouseWheelDown);
				}
			}
		};

		WheelInputHandler g_nodeDebugInputHandler;
	}

	bool InstallInputHandler()
	{
		bool success = true;
		if (!g_updateHandler) {
			auto* playerControls = RuntimeAccess::GetPlayerControls();
			if (!playerControls) {
				logger::error("Cannot install zoom updates: PlayerControls singleton is unavailable");
				success = false;
			} else {
				g_updateHandler = new ZoomUpdateHandler(playerControls->data);
				playerControls->RegisterHandler(g_updateHandler);
				logger::info("ReFined Zoom zoom update handler registered with PlayerControls");
			}
		}

		if (!g_nodeDebugInputHandlerInstalled) {
			auto* menuControls = RuntimeAccess::GetMenuControls();
			if (!menuControls) {
				logger::error("Cannot install node debugger hotkey: MenuControls singleton is unavailable");
				success = false;
			} else {
				menuControls->handlers.push_back(std::addressof(g_nodeDebugInputHandler));
				g_nodeDebugInputHandlerInstalled = true;
				logger::info("ReFined Zoom input handler registered with MenuControls");
			}
		}

		spdlog::default_logger()->flush();
		return success;
	}

	bool HandleZoomStep(bool a_zoomOut)
	{
		if (GetActiveProfile().empty()) {
			return false;
		}
		UpdateAiming(IsPlayerSighted());
		if (!g_zoomState.zooming) {
			return false;
		}
		AdjustZoom(a_zoomOut);
		UpdateModelFov();
		return g_zoomState.zooming;
	}

	bool IsAimPoseActive()
	{
		return g_poseActive;
	}

	bool IsAimPoseExiting()
	{
		return g_poseActive && !g_zoomState.aiming;
	}

	AimPose CurrentAimPose()
	{
		return g_poseTransition.Current(AimPoseTime());
	}

	bool ReadEquippedCameraOffset(RE::NiPoint3& a_offset)
	{
		const auto weapon = GetEquippedWeapon();
		auto* zoomData = weapon.instanceData ? weapon.instanceData->zoomData : nullptr;
		if (!zoomData) {
			return false;
		}
		const auto& offset = zoomData->zoomData.cameraOffset;
		if (!std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z)) {
			return false;
		}
		a_offset = offset;
		return true;
	}

	void RefreshModelFov()
	{
		UpdateModelFov();
	}

	bool CanApplyZoomSettings(const Settings& a_settings)
	{
		if (!g_zoomState.zooming || !g_zoomState.zoomData) {
			return true;
		}
		float minimum = 0.0F;
		float maximum = 0.0F;
		return CalculateZoomBounds(g_zoomState.originalMultiplier, a_settings, minimum, maximum) &&
			g_cameraOffset.CanApply(a_settings);
	}

	void RefreshZoomSettings(bool a_profileChanged)
	{
		if (g_zoomState.aiming) {
			if (a_profileChanged) {
				g_poseTransition.SetTarget(SettingsPose(), AimPoseTime(), g_poseDuration);
			} else {
				g_poseTransition.UpdateTarget(SettingsPose());
			}
			UpdateCameraOffset(CurrentAimPose(), true);
		}
		if (!g_zoomState.zooming || !g_zoomState.zoomData) {
			return;
		}
		const auto& settings = GetSettings();
		float minimum = 0.0F;
		float maximum = 0.0F;
		if (!CalculateZoomBounds(g_zoomState.originalMultiplier, settings, minimum, maximum)) {
			logger::error("Invalid zoom bounds for weapon 0x{:08X}; previous bounds retained", g_zoomState.weaponFormID);
			return;
		}
		g_zoomState.minimumMultiplier = minimum;
		g_zoomState.maximumMultiplier = maximum;
		const float clamped = a_profileChanged ?
			g_profileZoomMemory.Select(GetActiveProfile(), g_zoomState.originalMultiplier, minimum, maximum, settings.rememberZoomLevel) :
			std::clamp(g_zoomState.currentMultiplier, minimum, maximum);
		if (clamped != g_zoomState.currentMultiplier) {
			g_zoomState.currentMultiplier = clamped;
			g_zoomState.zoomData->zoomData.fovMult = clamped;
			g_zoomState.modelFovZoomTransition = true;
		}

	}

	void SetRememberZoomLevel(bool a_enabled)
	{
		if (!a_enabled) {
			g_profileZoomMemory.Forget(GetActiveProfile());
		} else if (g_zoomState.zooming) {
			g_profileZoomMemory.Remember(GetActiveProfile(), g_zoomState.currentMultiplier, true);
		}
	}

	void ForgetProfileZoom(const std::string& a_profile)
	{
		g_profileZoomMemory.Forget(a_profile);
	}

	void ResetZoomState()
	{
		EndAiming();
		RestoreCameraOffset();
		RestoreModelFov();
		g_zoomState = {};
		g_poseTransition = {};
		g_poseActive = false;
		g_poseDuration = 0.0F;
		g_profileZoomMemory.Clear();
		g_wasSighted = false;
		g_wasSeeThroughScopesEnabled = GetSettings().seeThroughScopes;
		g_sightedStateEntered.store(false);
	}
}
