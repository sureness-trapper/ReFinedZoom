#include "CameraOffset.h"

#include "Settings.h"

#include <cmath>

namespace ReFinedZoom
{
	void CameraOffsetOwnership::Capture(const RE::NiPoint3& a_original)
	{
		*this = {};
		original = a_original;
		last = a_original;
	}

	CameraOffsetUpdate CameraOffsetOwnership::Update(
		RE::NiPoint3& a_offset, const AimPose& a_pose, bool a_aiming, bool a_force, bool a_absolute)
	{
		if (!a_force && hasPose && a_pose.offsetX == lastPose.offsetX &&
			a_pose.offsetY == lastPose.offsetY && a_pose.offsetZ == lastPose.offsetZ) {
			return CameraOffsetUpdate::kSuccess;
		}
		if (adjusted && (a_offset.x != last.x || a_offset.y != last.y || a_offset.z != last.z)) {
			if (!a_aiming) {
				return CameraOffsetUpdate::kOwnershipLost;
			}
			original = a_offset;
		}
		// Absolute mode places the camera at the configured position instead of
		// shifting the weapon's own sighted camera offset.
		const RE::NiPoint3 next{
			a_absolute ? a_pose.offsetX : original.x + a_pose.offsetX,
			a_absolute ? a_pose.offsetY : original.y + a_pose.offsetY,
			a_absolute ? a_pose.offsetZ : original.z + a_pose.offsetZ
		};
		if (!std::isfinite(next.x) || !std::isfinite(next.y) || !std::isfinite(next.z)) {
			return CameraOffsetUpdate::kOverflow;
		}
		a_offset = next;
		last = next;
		adjusted = true;
		lastPose = a_pose;
		hasPose = true;
		return CameraOffsetUpdate::kSuccess;
	}

	void CameraOffsetOwnership::Restore(RE::NiPoint3& a_offset) const
	{
		if (adjusted && a_offset.x == last.x && a_offset.y == last.y && a_offset.z == last.z) {
			a_offset = original;
		}
	}

	bool CameraOffsetOwnership::CanApply(const Settings& a_settings) const
	{
		return std::isfinite(original.x + a_settings.offsetX) &&
			std::isfinite(original.y + a_settings.offsetY) &&
			std::isfinite(original.z + a_settings.offsetZ);
	}

	bool CameraOffsetOwnership::Adjusted() const
	{
		return adjusted;
	}

	bool CameraOffset::HasData() const
	{
		return zoomData != nullptr;
	}

	bool CameraOffset::Matches(const RE::BGSZoomData* a_data) const
	{
		return zoomData == a_data;
	}

	void CameraOffset::Capture(RE::BGSZoomData* a_data)
	{
		zoomData = a_data;
		formID = a_data->GetFormID();
		ownership.Capture(a_data->zoomData.cameraOffset);
	}

	void CameraOffset::Restore(RE::BGSZoomData* a_equipped)
	{
		if (!zoomData) {
			return;
		}
		auto* data = a_equipped == zoomData ? zoomData : RE::TESForm::GetFormByID<RE::BGSZoomData>(formID);
		if (data == zoomData) {
			ownership.Restore(data->zoomData.cameraOffset);
		} else if (ownership.Adjusted()) {
			logger::warn("Cannot restore camera offset: zoom form 0x{:08X} is unavailable", formID);
		}
		*this = {};
	}

	void CameraOffset::Update(RE::BGSZoomData* a_equipped, const AimPose& a_pose, bool a_aiming, bool a_force,
		bool a_absolute)
	{
		if (!zoomData) {
			return;
		}
		if (a_equipped != zoomData) {
			Restore(a_equipped);
			return;
		}
		switch (ownership.Update(zoomData->zoomData.cameraOffset, a_pose, a_aiming, a_force, a_absolute)) {
		case CameraOffsetUpdate::kSuccess:
			break;
		case CameraOffsetUpdate::kOwnershipLost:
			*this = {};
			break;
		case CameraOffsetUpdate::kOverflow:
			logger::error("Camera offset overflow for zoom form 0x{:08X}", formID);
			break;
		}
	}

	bool CameraOffset::CanApply(const Settings& a_settings) const
	{
		return ownership.CanApply(a_settings);
	}
}
