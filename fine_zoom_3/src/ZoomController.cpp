#include "ZoomController.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "NodeDebugUI.h"
#include "RE/Bethesda/MenuControls.h"
#include "RE/Bethesda/PlayerControls.h"

namespace FineZoom3
{
	namespace
	{
		constexpr std::uint32_t kMaxAimSnapshots = 16;
		constexpr std::int32_t kMouseWheelUp = 0x800;
		constexpr std::int32_t kMouseWheelDown = 0x900;
		constexpr std::int32_t kVirtualKeyF6 = 0x75;
		constexpr float kZoomStep = 0.5F;
		constexpr float kMinimumZoomRatio = 1.0F;
		constexpr float kMaximumZoomRatio = 4.0F;
		constexpr float kMinimumZoomMultiplier = 3.0F;
		constexpr float kReticleOffsetFitScale = 19.2218F;
		constexpr float kReticleOffsetFitShift = 3.2084F;
		constexpr float kReticleOffsetFitMinMultiplier = 1.5F;
		constexpr float kReticleOffsetFitMaxMultiplier = 50.0F;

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
			float originalCameraOffsetY{ 0.0F };
			float currentMultiplier{ 0.0F };
			float minimumMultiplier{ 0.0F };
			float maximumMultiplier{ 0.0F };
		};

		ZoomState g_zoomState;
		RE::PlayerInputHandler* g_inputHandler{ nullptr };
		bool g_nodeDebugInputHandlerInstalled{ false };
		std::uint32_t g_aimSnapshotCount{ 0 };
		bool g_snapshotLimitWarningLogged{ false };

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

		float CalculateReticleOffsetY(
			float a_originalOffsetY,
			float a_currentMultiplier,
			float a_originalMultiplier)
		{
			// Anchor the measured curve at each weapon's unmodified zoom and offset.
			const float currentMultiplier = std::clamp(
				a_currentMultiplier,
				kReticleOffsetFitMinMultiplier,
				kReticleOffsetFitMaxMultiplier);
			const float originalMultiplier = std::clamp(
				a_originalMultiplier,
				kReticleOffsetFitMinMultiplier,
				kReticleOffsetFitMaxMultiplier);
			return a_originalOffsetY -
				kReticleOffsetFitScale *
					std::log((currentMultiplier + kReticleOffsetFitShift) /
						(originalMultiplier + kReticleOffsetFitShift));
		}

		EquippedWeapon GetEquippedWeapon()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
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

		bool IsAiming()
		{
			auto* playerCamera = RE::PlayerCamera::GetSingleton();
			if (!playerCamera) {
				return false;
			}

			const auto ironSightsState = playerCamera->GetState(RE::CameraStates::kIronSights);
			const auto* camera = ironSightsState ? ironSightsState->camera : nullptr;
			return camera && camera->enabled;
		}

		void LogAimSnapshot(
			std::uint32_t a_snapshotNumber,
			const EquippedWeapon& a_weapon)
		{
			logger::info("FineZoom3 aiming snapshot {} (zoom multiplier may be adjusted)", a_snapshotNumber);

			if (!a_weapon.form) {
				logger::info("Equipped gun: none");
				spdlog::default_logger()->flush();
				return;
			}

			logger::info("Equipped gun: formID=0x{:08X}", a_weapon.form->GetFormID());
			if (!a_weapon.instanceData) {
				logger::warn("Aiming snapshot: weapon instance data is unavailable");
				spdlog::default_logger()->flush();
				return;
			}

			auto* zoomData = a_weapon.instanceData->zoomData;
			auto* rangedData = a_weapon.instanceData->rangedData;
			if (zoomData) {
				logger::info(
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
				logger::info("Zoom data: none");
			}

			if (rangedData) {
				logger::info("Sighted transition: {:.4f} seconds", rangedData->sightedTransitionSeconds);
			} else {
				logger::info("Ranged data: none");
			}

			spdlog::default_logger()->flush();
		}

		void EndAiming()
		{
			if (g_zoomState.zooming && g_zoomState.zoomData) {
				g_zoomState.zoomData->zoomData.fovMult = g_zoomState.originalMultiplier;
				g_zoomState.zoomData->zoomData.cameraOffset.y = g_zoomState.originalCameraOffsetY;
				logger::info(
					"Restored weapon 0x{:08X} zoom multiplier to {:.4f} and cameraOffset.y to {:.4f}",
					g_zoomState.weaponFormID,
					g_zoomState.originalMultiplier,
					g_zoomState.originalCameraOffsetY);
			}
			g_zoomState = {};
		}

		void BeginAiming(const EquippedWeapon& a_weapon)
		{
			g_zoomState.aiming = true;
			if (a_weapon.form) {
				g_zoomState.weaponFormID = a_weapon.form->GetFormID();
			}

			if (const auto snapshotNumber = ReserveAimSnapshot()) {
				LogAimSnapshot(*snapshotNumber, a_weapon);
			}

			if (!a_weapon.instanceData || !a_weapon.instanceData->zoomData) {
				logger::info("Scroll zoom unavailable: equipped weapon has no zoom data");
				spdlog::default_logger()->flush();
				return;
			}

			auto* zoomData = a_weapon.instanceData->zoomData;
			const float originalMultiplier = zoomData->zoomData.fovMult;
			if (!std::isfinite(originalMultiplier) || originalMultiplier < kMinimumZoomMultiplier) {
				logger::info(
					"Scroll zoom skipped: multiplier {:.4f} is below the scope threshold {:.4f}",
					originalMultiplier,
					kMinimumZoomMultiplier);
				spdlog::default_logger()->flush();
				return;
			}

			g_zoomState.zoomData = zoomData;
			g_zoomState.originalMultiplier = originalMultiplier;
			g_zoomState.originalCameraOffsetY = zoomData->zoomData.cameraOffset.y;
			g_zoomState.minimumMultiplier = originalMultiplier * kMinimumZoomRatio;
			g_zoomState.maximumMultiplier = originalMultiplier * kMaximumZoomRatio;
			g_zoomState.currentMultiplier = g_zoomState.minimumMultiplier;
			g_zoomState.zooming = true;

			zoomData->zoomData.fovMult = g_zoomState.currentMultiplier;
			zoomData->zoomData.cameraOffset.y = CalculateReticleOffsetY(
				g_zoomState.originalCameraOffsetY,
				g_zoomState.currentMultiplier,
				g_zoomState.originalMultiplier);
			logger::info(
				"Scroll zoom active: multiplier {:.4f} (range {:.4f}..{:.4f}), "
				"calculated cameraOffset.y={:.4f}",
				g_zoomState.currentMultiplier,
				g_zoomState.minimumMultiplier,
				g_zoomState.maximumMultiplier,
				zoomData->zoomData.cameraOffset.y);
			spdlog::default_logger()->flush();
		}

		void UpdateAiming()
		{
			if (!IsAiming()) {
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

		void AdjustZoom(bool a_wheelDown)
		{
			if (!g_zoomState.zooming || !g_zoomState.zoomData) {
				return;
			}

			const float delta = a_wheelDown ? -kZoomStep : kZoomStep;
			const float nextMultiplier = std::clamp(
				g_zoomState.currentMultiplier + delta,
				g_zoomState.minimumMultiplier,
				g_zoomState.maximumMultiplier);
			if (nextMultiplier == g_zoomState.currentMultiplier) {
				return;
			}

			g_zoomState.currentMultiplier = nextMultiplier;
			g_zoomState.zoomData->zoomData.fovMult = nextMultiplier;
			const float newCameraOffsetY = CalculateReticleOffsetY(
				g_zoomState.originalCameraOffsetY,
				nextMultiplier,
				g_zoomState.originalMultiplier);
			g_zoomState.zoomData->zoomData.cameraOffset.y = newCameraOffsetY;
			logger::info(
				"Weapon 0x{:08X}: zoom multiplier={:.4f}, calculated cameraOffset.y={:.4f}",
				g_zoomState.weaponFormID,
				nextMultiplier,
				newCameraOffsetY);
			spdlog::default_logger()->flush();
		}

		class NodeDebugInputHandler final :
			public RE::BSInputEventUser
		{
		public:
			bool ShouldHandleEvent(const RE::InputEvent* a_event) override
			{
				return a_event &&
					a_event->eventType == RE::INPUT_EVENT_TYPE::kButton &&
					a_event->device == RE::INPUT_DEVICE::kKeyboard;
			}

			void HandleEvent(const RE::ButtonEvent* a_event) override
			{
				if (!a_event || !a_event->JustPressed() || a_event->idCode != kVirtualKeyF6) {
					return;
				}
				logger::info("F6 received by FineZoom3 node debugger input handler");
				spdlog::default_logger()->flush();
				NodeDebugUI::Toggle();
			}
		};

		NodeDebugInputHandler g_nodeDebugInputHandler;

		class ScrollZoomInputHandler final :
			public RE::PlayerInputHandler
		{
		public:
			explicit ScrollZoomInputHandler(RE::PlayerControlsData& a_data) :
				PlayerInputHandler(a_data)
			{
				inputEventHandlingEnabled = true;
			}

			bool ShouldHandleEvent(const RE::InputEvent* a_event) override
			{
				return a_event && a_event->As<RE::ButtonEvent>();
			}

			void HandleEvent(const RE::ButtonEvent* a_event) override
			{
				if (!a_event || !a_event->JustPressed()) {
					return;
				}

				if (*a_event->device != RE::INPUT_DEVICE::kMouse) {
					return;
				}

				const auto id = a_event->idCode;
				if (id != kMouseWheelUp && id != kMouseWheelDown) {
					return;
				}

				if (!IsAiming()) {
					return;
				}

				UpdateAiming();
				AdjustZoom(id == kMouseWheelDown);
			}

			void PerFrameUpdate() override
			{
				UpdateAiming();
			}
		};
	}

	bool InstallInputHandler()
	{
		bool success = true;
		if (!g_inputHandler) {
			auto* playerControls = RE::PlayerControls::GetSingleton();
			if (!playerControls) {
				logger::error("Cannot install scroll zoom: PlayerControls singleton is unavailable");
				success = false;
			} else {
				g_inputHandler = new ScrollZoomInputHandler(playerControls->data);
				playerControls->RegisterHandler(g_inputHandler);
				logger::info("FineZoom3 scroll input handler registered");
			}
		}

		if (!g_nodeDebugInputHandlerInstalled) {
			auto* menuControls = RE::MenuControls::GetSingleton();
			if (!menuControls) {
				logger::error("Cannot install node debugger hotkey: MenuControls singleton is unavailable");
				success = false;
			} else {
				menuControls->handlers.push_back(std::addressof(g_nodeDebugInputHandler));
				g_nodeDebugInputHandlerInstalled = true;
				logger::info("FineZoom3 node debugger input handler registered with MenuControls");
			}
		}

		spdlog::default_logger()->flush();
		return success;
	}

	void ResetZoomState()
	{
		EndAiming();
	}
}
