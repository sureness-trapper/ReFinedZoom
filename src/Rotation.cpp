#include "PluginUIInternal.h"

#include <algorithm>
#include <cmath>

#include "RuntimeAccess.h"

namespace ReFinedZoom::PluginUI::Detail
{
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
	int g_rotationLogFrames{ 0 };
	RotationAngles g_rotationAngles{};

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

	float MaxMatrixDiff(const RE::NiMatrix3& a_lhs, const RE::NiMatrix3& a_rhs)
	{
		float result = 0.0F;
		for (std::size_t row = 0; row < 3; ++row) {
			for (std::size_t column = 0; column < 3; ++column) {
				result = std::max(result, std::abs(a_lhs.entry[row][column] - a_rhs.entry[row][column]));
			}
		}
		return result;
	}

	void LogRotationFrame(
		RE::NiAVObject* a_root,
		const RE::NiMatrix3& a_rootWorld,
		const RE::NiMatrix3& a_boneWorld,
		const RotationAngles& a_angles,
		const RE::NiMatrix3& a_baseline,
		const RE::NiMatrix3& a_written,
		bool a_overwritten)
	{
		float rootX = 0.0F;
		float rootY = 0.0F;
		float rootZ = 0.0F;
		a_rootWorld.ToEulerAnglesXYZ(rootX, rootY, rootZ);
		float boneX = 0.0F;
		float boneY = 0.0F;
		float boneZ = 0.0F;
		a_boneWorld.ToEulerAnglesXYZ(boneX, boneY, boneZ);
		float writtenX = 0.0F;
		float writtenY = 0.0F;
		float writtenZ = 0.0F;
		a_written.ToEulerAnglesXYZ(writtenX, writtenY, writtenZ);
		float cameraX = -999.0F;
		float cameraY = -999.0F;
		float cameraZ = -999.0F;
		bool sameNode = false;
		auto* camera = RuntimeAccess::GetPlayerCamera();
		auto* cameraRoot = camera ? camera->cameraRoot.get() : nullptr;
		if (cameraRoot) {
			cameraRoot->GetWorldRotate().ToEulerAnglesXYZ(cameraX, cameraY, cameraZ);
			sameNode = cameraRoot == a_root;
		}

		float worldX = 0.0F;
		float worldY = 0.0F;
		float worldZ = 0.0F;
		const RE::NiMatrix3 world = g_rotationNode->GetWorldRotate();
		world.ToEulerAnglesXYZ(worldX, worldY, worldZ);

		const RE::NiMatrix3 rotation = AddRotation(RE::NiMatrix3::IDENTITY, a_angles);
		const RE::NiMatrix3 parentComposition = a_boneWorld * g_rotationNode->local.rotate;
		const float parentDeviation = MaxMatrixDiff(parentComposition, world);
		const float rootOrthoDeviation =
			MaxMatrixDiff(a_rootWorld * a_rootWorld.Transpose(), RE::NiMatrix3::IDENTITY);
		const float boneOrthoDeviation =
			MaxMatrixDiff(a_boneWorld * a_boneWorld.Transpose(), RE::NiMatrix3::IDENTITY);
		const RE::NiMatrix3 delta = world * a_baseline.Transpose() * a_boneWorld.Transpose();
		const RE::NiMatrix3 screen = a_rootWorld.Transpose() * delta * a_rootWorld;
		const float deviation = MaxMatrixDiff(screen, rotation);
		const RE::BSFixedString helperName{ kChestHelperName };
		const bool nodeOk = a_root && a_root->GetObjectByName(helperName) == g_rotationNode.get();

		logger::debug(
			"RZ frame: pose=({:.3f}, {:.3f}, {:.3f}) root=({:.3f}, {:.3f}, {:.3f}) "
			"bone=({:.3f}, {:.3f}, {:.3f}) camera=({:.3f}, {:.3f}, {:.3f}) "
			"world=({:.3f}, {:.3f}, {:.3f}) wrote=({:.3f}, {:.3f}, {:.3f}) "
			"screenDev={:.5f} parentDev={:.5f} rtOrtho={:.5f} rbOrtho={:.5f} "
			"sameNode={} nodeOK={} overwritten={}",
			a_angles.x, a_angles.y, a_angles.z,
			rootX, rootY, rootZ,
			boneX, boneY, boneZ,
			cameraX, cameraY, cameraZ,
			worldX, worldY, worldZ,
			writtenX, writtenY, writtenZ,
			deviation, parentDeviation, rootOrthoDeviation, boneOrthoDeviation,
			sameNode, nodeOk, a_overwritten);
		spdlog::default_logger()->flush();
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
		const bool overwritten = g_rotationActive &&
			!SameRotation(g_rotationNode->local.rotate, g_rotationLastWritten);
		if (!g_rotationActive || overwritten) {
			g_rotationBaseline = g_rotationNode->local.rotate;
		}
		// The settings' yaw/roll/pitch drive the node's X/Y/Z axes respectively,
		// in the root frame, conjugated into the parent bone's frame each frame.
		auto* parent = g_rotationNode->parent;
		const RE::NiMatrix3 rootWorld = root->GetWorldRotate();
		const RE::NiMatrix3 boneWorld = parent ? parent->GetWorldRotate() : rootWorld;
		g_rotationLastWritten = ConjugateToParentFrame(rootWorld, boneWorld, angles, g_rotationBaseline);
		g_rotationNode->local.rotate = g_rotationLastWritten;
		g_rotationActive = true;
		g_rotationNeedsApply = false;
		g_rotationAngles = angles;
		if (spdlog::should_log(spdlog::level::debug) && ++g_rotationLogFrames % 30 == 0) {
			LogRotationFrame(root, rootWorld, boneWorld, angles, g_rotationBaseline, g_rotationLastWritten, overwritten);
		}
	}

}
