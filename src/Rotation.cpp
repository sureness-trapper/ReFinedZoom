#include "PluginUIInternal.h"

#include <cmath>

#include "RuntimeAccess.h"

namespace ReFinedZoom::PluginUI::Detail
{
	constexpr float kDegreesToRadians = 0.01745329252F;
	constexpr float kMatrixComparisonTolerance = 0.0005F;

	std::vector<RE::NiPointer<RE::NiNode>> g_helperBones;
	RE::NiPointer<RE::NiAVObject> g_rotationRoot;
	RE::NiPointer<RE::NiAVObject> g_rotationNode;
	RE::NiMatrix3 g_rotationBaseline;
	RE::NiMatrix3 g_rotationLastWritten;
	bool g_rotationActive{ false };
	bool g_rotationAttempted{ false };
	bool g_rotationNeedsApply{ false };
	bool g_rotationWasPreviewing{ false };
	bool g_rotationOwnershipLost{ false };
	RotationAngles g_rotationAngles{};

	RE::NiMatrix3 Multiply(const RE::NiMatrix3& a_lhs, const RE::NiMatrix3& a_rhs)
	{
		RE::NiMatrix3 result;
		for (std::size_t row = 0; row < 3; ++row) {
			for (std::size_t column = 0; column < 3; ++column) {
				result.entry[row][column] =
					a_lhs.entry[row][0] * a_rhs.entry[0][column] +
					a_lhs.entry[row][1] * a_rhs.entry[1][column] +
					a_lhs.entry[row][2] * a_rhs.entry[2][column];
			}
			result.entry[row].w = a_lhs.entry[row].w;
		}
		return result;
	}

	RE::NiMatrix3 RotationX(float a_angle)
	{
		RE::NiMatrix3 result;
		result.MakeIdentity();
		const float cosine = std::cos(a_angle);
		const float sine = std::sin(a_angle);
		result.entry[1][1] = cosine;
		result.entry[1][2] = -sine;
		result.entry[2][1] = sine;
		result.entry[2][2] = cosine;
		return result;
	}

	RE::NiMatrix3 RotationY(float a_angle)
	{
		RE::NiMatrix3 result;
		result.MakeIdentity();
		const float cosine = std::cos(a_angle);
		const float sine = std::sin(a_angle);
		result.entry[0][0] = cosine;
		result.entry[0][2] = sine;
		result.entry[2][0] = -sine;
		result.entry[2][2] = cosine;
		return result;
	}

	RE::NiMatrix3 RotationZ(float a_angle)
	{
		RE::NiMatrix3 result;
		result.MakeIdentity();
		const float cosine = std::cos(a_angle);
		const float sine = std::sin(a_angle);
		result.entry[0][0] = cosine;
		result.entry[0][1] = -sine;
		result.entry[1][0] = sine;
		result.entry[1][1] = cosine;
		return result;
	}

	RE::NiMatrix3 AddRotation(const RE::NiMatrix3& a_rotation, const RotationAngles& a_angles)
	{
		auto result = Multiply(a_rotation, RotationX(a_angles.x * kDegreesToRadians));
		result = Multiply(result, RotationY(a_angles.y * kDegreesToRadians));
		return Multiply(result, RotationZ(a_angles.z * kDegreesToRadians));
	}

	bool SameRotation(const RE::NiMatrix3& a_lhs, const RE::NiMatrix3& a_rhs)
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

	RE::NiNode* GetOrInsertChestHelper(
		RE::NiAVObject* a_root,
		RE::NiAVObject* a_target,
		const RE::BSFixedString& a_targetName)
	{
		if (!a_root || !a_target) {
			return nullptr;
		}

		static const RE::BSFixedString kHelperBoneName{ kChestHelperName };
		if (auto* existing = a_root->GetObjectByName(kHelperBoneName)) {
			auto* existingNode = existing->IsNode();
			if (existingNode && existingNode->GetObjectByName(a_targetName) == a_target) {
				return existingNode;
			}
			logger::warn(
				"Chest helper: found '{}' but it does not contain the resolved '{}'; refusing to alter the scene tree",
				kChestHelperName,
				a_targetName.c_str());
			spdlog::default_logger()->flush();
			return nullptr;
		}

		auto* parent = a_target->parent;
		if (!parent) {
			logger::warn("Chest helper: target '{}' has no parent node", a_targetName.c_str());
			spdlog::default_logger()->flush();
			return nullptr;
		}

		bool foundTarget = false;
		for (std::uint16_t i = 0; i < parent->children.end_index(); ++i) {
			if (parent->children[i].get() == a_target) {
				foundTarget = true;
				break;
			}
		}
		if (!foundTarget) {
			logger::warn("Chest helper: target '{}' is missing from its parent node's child list", a_targetName.c_str());
			spdlog::default_logger()->flush();
			return nullptr;
		}

		auto* inserted = new RE::NiNode(1);
		if (!inserted) {
			SetStatus("Could not allocate the Chest helper node.");
			return nullptr;
		}
		g_helperBones.emplace_back(inserted);
		inserted->name = kHelperBoneName;
		inserted->local.MakeIdentity();
		inserted->world = parent->world;

		RE::NiPointer<RE::NiAVObject> targetReference;
		parent->DetachChild(a_target, targetReference);
		a_target->parent = nullptr;

		parent->AttachChild(inserted, true);
		inserted->parent = parent;
		inserted->AttachChild(a_target, true);

		logger::info(
			"Inserted Chest helper '{}' above '{}' (0x{:X})",
			kChestHelperName,
			a_targetName.c_str(),
			reinterpret_cast<std::uintptr_t>(a_target));
		spdlog::default_logger()->flush();
		return inserted;
	}

	void RestoreRotation()
	{
		if (g_rotationActive && g_rotationNode &&
			SameRotation(g_rotationNode->local.rotate, g_rotationLastWritten)) {
			g_rotationNode->local.rotate = g_rotationBaseline;
		}
		g_rotationNode.reset();
		g_rotationActive = false;
	}

	void SuspendRotationForTest(RE::NiAVObject* a_node)
	{
		if (a_node == g_rotationNode.get()) {
			RestoreRotation();
			g_rotationAttempted = false;
		}
	}

	void MarkRotationDirty()
	{
		g_rotationNeedsApply = true;
	}

	void UpdateHelperRotation(bool a_active, const AimPose& a_pose)
	{
		if (!a_active) {
			RestoreRotation();
			g_rotationRoot.reset();
			g_rotationAttempted = false;
			g_rotationNeedsApply = true;
			g_rotationWasPreviewing = false;
			g_rotationOwnershipLost = false;
			return;
		}

		if (!IsAimPoseExiting()) {
			g_rotationOwnershipLost = false;
		} else if (g_rotationOwnershipLost) {
			return;
		} else if (g_rotationActive && g_rotationNode &&
			!SameRotation(g_rotationNode->local.rotate, g_rotationLastWritten)) {
			RestoreRotation();
			g_rotationOwnershipLost = true;
			return;
		}

		auto* player = RuntimeAccess::GetPlayerCharacter();
		auto* root = player ? player->Get3D(true) : nullptr;
		if (root != g_rotationRoot.get()) {
			RestoreRotation();
			g_rotationRoot = root;
			g_rotationAttempted = false;
			g_rotationNeedsApply = true;
		}

		const bool previewing = g_settingsWindow && g_settingsWindow->IsOpen.load();
		if (g_rotationWasPreviewing && !previewing) {
			g_rotationNeedsApply = true;
		}
		g_rotationWasPreviewing = previewing;
		if (a_pose.pitch == 0.0F && a_pose.yaw == 0.0F && a_pose.roll == 0.0F) {
			RestoreRotation();
			g_rotationAttempted = false;
			g_rotationNeedsApply = false;
			return;
		}
		if (!root) {
			return;
		}
		if (IsTestingHelper(root)) {
			g_rotationAttempted = false;
			g_rotationNeedsApply = true;
			return;
		}
		if (!g_rotationNode && !g_rotationAttempted) {
			g_rotationAttempted = true;
			const std::string boneName = GetRotationBone();
			const RE::BSFixedString targetName{ boneName };
			auto* target = root->GetObjectByName(targetName);
			if (!target) {
				g_rotationAttempted = false;
				SetStatus("Cannot rotate viewmodel: '" + boneName + "' was not found.");
				logger::warn("Cannot rotate viewmodel: '{}' was not found", boneName);
				return;
			}
			auto* helper = GetOrInsertChestHelper(root, target, targetName);
			if (!helper) {
				g_rotationAttempted = false;
				SetStatus("Cannot rotate viewmodel: rotation helper insertion failed.");
				return;
			}
			g_rotationNode = helper;
			g_rotationNeedsApply = true;
		}
		if (!g_rotationNode) {
			return;
		}
		const RotationAngles angles{ a_pose.yaw, a_pose.roll, a_pose.pitch };
		if (!g_rotationNeedsApply && g_rotationAngles.x == angles.x &&
			g_rotationAngles.y == angles.y && g_rotationAngles.z == angles.z) {
			return;
		}
		if (!g_rotationActive || !SameRotation(g_rotationNode->local.rotate, g_rotationLastWritten)) {
			g_rotationBaseline = g_rotationNode->local.rotate;
		}
		// The settings' yaw/roll/pitch drive the node's X/Y/Z axes respectively.
		g_rotationLastWritten = AddRotation(g_rotationBaseline, angles);
		g_rotationNode->local.rotate = g_rotationLastWritten;
		g_rotationActive = true;
		g_rotationNeedsApply = false;
		g_rotationAngles = angles;
	}

}
