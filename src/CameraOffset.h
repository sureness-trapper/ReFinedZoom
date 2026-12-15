#pragma once

#include "AimPose.h"

#include "RE/N/NiPoint3.h"

#include <cstdint>

namespace RE
{
	class BGSZoomData;
}

namespace ReFinedZoom
{
	struct Settings;

	enum class CameraOffsetUpdate
	{
		kSuccess,
		kOwnershipLost,
		kOverflow
	};

	class CameraOffsetOwnership
	{
	public:
		void Capture(const RE::NiPoint3& a_original);
		// When a_absolute is true the pose offset replaces the captured original
		// instead of being added to it.
		CameraOffsetUpdate Update(RE::NiPoint3& a_offset, const AimPose& a_pose, bool a_aiming, bool a_force,
			bool a_absolute = false);
		void Restore(RE::NiPoint3& a_offset) const;
		bool CanApply(const Settings& a_settings) const;
		bool Adjusted() const;

	private:
		RE::NiPoint3 original{};
		RE::NiPoint3 last{};
		bool adjusted{ false };
		AimPose lastPose{};
		bool hasPose{ false };
	};

	class CameraOffset
	{
	public:
		bool HasData() const;
		bool Matches(const RE::BGSZoomData* a_data) const;
		void Capture(RE::BGSZoomData* a_data);
		void Restore(RE::BGSZoomData* a_equipped);
		void Update(RE::BGSZoomData* a_equipped, const AimPose& a_pose, bool a_aiming, bool a_force = false,
		bool a_absolute = false);
		bool CanApply(const Settings& a_settings) const;

	private:
		RE::BGSZoomData* zoomData{ nullptr };
		std::uint32_t formID{ 0 };
		CameraOffsetOwnership ownership;
	};
}
