#pragma once

#include "RE/N/NiMatrix3.h"

#include <cmath>
#include <cstddef>

namespace ReFinedZoom::PluginUI::Detail
{
	inline constexpr float kDegreesToRadians = 0.01745329252F;
	inline constexpr float kMatrixComparisonTolerance = 0.0005F;

	struct RotationAngles
	{
		float x{ 0.0F };
		float y{ 0.0F };
		float z{ 0.0F };
	};

	// NiMatrix3::entry is indexed [column][row]; NiMatrix3::operator* is the
	// standard matrix product for that layout. The builders below produce the
	// true Rx/Ry/Rz for that layout, verified by vector pins in the tests.
	inline RE::NiMatrix3 RotationX(float a_angle)
	{
		RE::NiMatrix3 result;
		result.MakeIdentity();
		const float cosine = std::cos(a_angle);
		const float sine = std::sin(a_angle);
		result.entry[1][1] = cosine;
		result.entry[2][1] = -sine;
		result.entry[1][2] = sine;
		result.entry[2][2] = cosine;
		return result;
	}

	inline RE::NiMatrix3 RotationY(float a_angle)
	{
		RE::NiMatrix3 result;
		result.MakeIdentity();
		const float cosine = std::cos(a_angle);
		const float sine = std::sin(a_angle);
		result.entry[0][0] = cosine;
		result.entry[2][0] = sine;
		result.entry[0][2] = -sine;
		result.entry[2][2] = cosine;
		return result;
	}

	inline RE::NiMatrix3 RotationZ(float a_angle)
	{
		RE::NiMatrix3 result;
		result.MakeIdentity();
		const float cosine = std::cos(a_angle);
		const float sine = std::sin(a_angle);
		result.entry[0][0] = cosine;
		result.entry[1][0] = -sine;
		result.entry[0][1] = sine;
		result.entry[1][1] = cosine;
		return result;
	}

	// Composes base * Rx(x) * Rz(z) * Ry(y): the rightmost factor applies
	// first, so the applied order is roll -> yaw -> pitch. Roll cants before
	// the aim angles act, keeping the aim direction invariant under roll
	// instead of dragging the yawed aim axis by the roll amount.
	inline RE::NiMatrix3 AddRotation(const RE::NiMatrix3& a_rotation, const RotationAngles& a_angles)
	{
		auto result = a_rotation * RotationX(a_angles.x * kDegreesToRadians);
		result = result * RotationZ(a_angles.z * kDegreesToRadians);
		return result * RotationY(a_angles.y * kDegreesToRadians);
	}

	inline bool SameRotation(const RE::NiMatrix3& a_lhs, const RE::NiMatrix3& a_rhs)
	{
		for (std::size_t row = 0; row < 3; ++row) {
			for (std::size_t column = 0; column < 3; ++column) {
				if (std::abs(a_lhs.entry[row][column] - a_rhs.entry[row][column]) >
					kMatrixComparisonTolerance) {
					return false;
				}
			}
		}
		return true;
	}

	inline RE::NiMatrix3 ConjugateToParentFrame(
		const RE::NiMatrix3& a_rootWorld,
		const RE::NiMatrix3& a_boneWorld,
		const RotationAngles& a_angles,
		const RE::NiMatrix3& a_baseline)
	{
		const RE::NiMatrix3 frame = a_rootWorld.Transpose() * a_boneWorld;
		const RE::NiMatrix3 rotation = AddRotation(RE::NiMatrix3::IDENTITY, a_angles);
		return (frame.Transpose() * rotation) * (frame * a_baseline);
	}
}