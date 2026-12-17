#include "TestSupport.h"

#include "RE/N/NiPoint3.h"
#include "RotationMath.h"

#include <cmath>

namespace SettingsTests
{
	bool RotationMath()
	{
		using namespace ReFinedZoom::PluginUI::Detail;

		const float angle = 0.5F;
		const float cosine = std::cos(angle);
		const float sine = std::sin(angle);
		const float tolerance = 0.001F;

		const RE::NiPoint3 rotatedX = RotationX(angle) * RE::NiPoint3{ 0.0F, 1.0F, 0.0F };
		TEST_REQUIRE_FALSE(std::abs(rotatedX.x) > tolerance ||
			std::abs(rotatedX.y - cosine) > tolerance ||
			std::abs(rotatedX.z - sine) > tolerance);

		const RE::NiPoint3 rotatedY = RotationY(angle) * RE::NiPoint3{ 0.0F, 0.0F, 1.0F };
		TEST_REQUIRE_FALSE(std::abs(rotatedY.x - sine) > tolerance ||
			std::abs(rotatedY.y) > tolerance ||
			std::abs(rotatedY.z - cosine) > tolerance);

		const RE::NiPoint3 rotatedZ = RotationZ(angle) * RE::NiPoint3{ 1.0F, 0.0F, 0.0F };
		TEST_REQUIRE_FALSE(std::abs(rotatedZ.x - cosine) > tolerance ||
			std::abs(rotatedZ.y - sine) > tolerance ||
			std::abs(rotatedZ.z) > tolerance);

		const RotationAngles angles{ 0.3F, -0.2F, 0.1F };
		const RotationAngles zero{};
		const RE::NiMatrix3& identity = RE::NiMatrix3::IDENTITY;

		const RE::NiMatrix3 plain = AddRotation(identity, angles);
		const RE::NiMatrix3 identityFrame = ConjugateToParentFrame(
			identity, identity, angles, identity);
		TEST_REQUIRE_FALSE(!SameRotation(identityFrame, plain));

		const RE::NiMatrix3 rootWorld = RotationY(0.7F);
		const RE::NiMatrix3 boneWorld = RotationX(0.4F) * RotationY(0.9F);
		const RE::NiMatrix3 baseline = RotationZ(0.25F);

		const RE::NiMatrix3 zeroAngles = ConjugateToParentFrame(
			rootWorld, boneWorld, zero, baseline);
		TEST_REQUIRE_FALSE(!SameRotation(zeroAngles, baseline));

		const RE::NiMatrix3 local = ConjugateToParentFrame(
			rootWorld, boneWorld, angles, baseline);
		const RE::NiMatrix3 expectedWorld = rootWorld *
			(plain * (rootWorld.Transpose() * (boneWorld * baseline)));
		const RE::NiMatrix3 actualWorld = boneWorld * local;
		TEST_REQUIRE_FALSE(!SameRotation(actualWorld, expectedWorld));

		// AddRotation takes degrees; the builders take radians. Roll is the Y
		// slot and yaw the Z slot (AimPoseAngles ordering).
		const RE::NiPoint3 aim{ 0.0F, 1.0F, 0.0F };
		const RE::NiMatrix3 rollOnly = AddRotation(identity, RotationAngles{ 0.0F, 30.0F, 0.0F });
		const RE::NiPoint3 rollOnlyAim = rollOnly * aim;
		TEST_REQUIRE_FALSE(std::abs(rollOnlyAim.x) > tolerance ||
			std::abs(rollOnlyAim.y - 1.0F) > tolerance ||
			std::abs(rollOnlyAim.z) > tolerance);

		const RE::NiMatrix3 combo = AddRotation(identity, RotationAngles{ 0.0F, 30.0F, 20.0F });
		const RE::NiPoint3 comboAim = combo * aim;
		const RE::NiPoint3 yawedAim = RotationZ(20.0F * kDegreesToRadians) * aim;
		TEST_REQUIRE_FALSE(std::abs(comboAim.x - yawedAim.x) > tolerance ||
			std::abs(comboAim.y - yawedAim.y) > tolerance ||
			std::abs(comboAim.z - yawedAim.z) > tolerance);

		return true;
	}
}