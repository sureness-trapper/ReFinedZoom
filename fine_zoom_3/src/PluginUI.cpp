#include "PluginUI.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "RuntimeAccess.h"
#include "Settings.h"
#include "ZoomController.h"
#include "third_party/F4SEMenuFramework.h"

namespace FineZoom3::PluginUI
{
	namespace
	{
		constexpr std::size_t kMaxNodes = 512;
		constexpr std::uint32_t kMaxTreeDepth = 32;
		constexpr float kDegreesToRadians = 0.01745329252F;
		constexpr float kMatrixComparisonTolerance = 0.0005F;
		constexpr const char* kChestHelperName = "ScrollZoomReFined_ChestHelper";
		// Kept at its existing id so users' saved bindings survive.
		constexpr const char* kSettingsHotkeyId = "ScrollZoomReFined.NodeDebugger";

		struct KeyOption
		{
			const char* name;
			unsigned int code;
		};

		constexpr KeyOption kKeyOptions[] = {
#define SCROLL_ZOOM_KEY_OPTION(ident, name, code) \
	{ name, code },
			F4SEMF_DIK_LIST(SCROLL_ZOOM_KEY_OPTION)
#undef SCROLL_ZOOM_KEY_OPTION
		};

		// Rotation in degrees about each node-local axis, applied in X, Y, Z order.
		struct RotationAngles
		{
			float x{ 0.0F };
			float y{ 0.0F };
			float z{ 0.0F };
		};

		struct NodeEntry
		{
			RE::NiPointer<RE::NiAVObject> object;
			std::string name;
			std::string path;
			std::uint32_t depth{ 0 };
		};

		struct UiNode
		{
			std::string name;
			std::string path;
			std::uint32_t depth{ 0 };
		};

		enum class CommandType
		{
			kScan,
			kSelect,
			kApply,
			kInsertHelper,
			kRestore,
			kSettings,
			kLoadProfile,
			kSaveProfile,
			kCreateProfile,
			kDuplicateProfile,
			kDeleteProfile,
			kCycleProfile
		};

		struct Command
		{
			CommandType type{ CommandType::kScan };
			std::int32_t index{ -1 };
			RotationAngles angles;
			Settings settings;
			std::string name;
			std::string sourceProfile;
			std::uint64_t sourceGeneration{ 0 };
		};

		// The ImGui callback runs on the render thread; it only reads this snapshot and
		// queues commands. All scene-graph access happens on the game thread.
		std::mutex g_uiMutex;
		std::vector<UiNode> g_uiNodes;
		std::int32_t g_uiSelected{ -1 };
		bool g_uiTestActive{ false };
		std::string g_uiStatus;
		std::vector<Command> g_commands;
		Settings g_uiSettings;
		Settings g_pendingUiSettings;
		bool g_hasPendingUiSettings{ false };
		std::vector<std::string> g_uiProfiles;
		std::string g_uiActiveProfile;
		std::uint64_t g_uiProfileGeneration{ 0 };
		std::uint64_t g_profileGeneration{ 0 };
		constexpr const char* kProfileHotkeyId = "ScrollZoomReFined.NextProfile";
		MENU_WINDOW g_window{ nullptr };
		MENU_WINDOW g_settingsWindow{ nullptr };
		std::atomic<bool> g_previewTaskPending{ false };

		std::vector<NodeEntry> g_nodes;
		std::int32_t g_selectedNode{ -1 };
		RE::NiPointer<RE::NiAVObject> g_testNode;
		RE::NiMatrix3 g_testBaseline;
		RE::NiMatrix3 g_testLastWritten;
		bool g_testActive{ false };
		std::vector<RE::NiPointer<RE::NiNode>> g_helperBones;
		RE::NiPointer<RE::NiAVObject> g_rotationRoot;
		RE::NiPointer<RE::NiAVObject> g_rotationNode;
		RE::NiMatrix3 g_rotationBaseline;
		RE::NiMatrix3 g_rotationLastWritten;
		bool g_rotationActive{ false };
		bool g_rotationAttempted{ false };
		bool g_rotationNeedsApply{ false };
		bool g_rotationWasPreviewing{ false };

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

		void RestoreTest()
		{
			if (!g_testActive || !g_testNode) {
				g_testActive = false;
				g_testNode.reset();
				return;
			}

			auto* node = g_testNode.get();
			if (SameRotation(node->local.rotate, g_testLastWritten)) {
				node->local.rotate = g_testBaseline;
			}
			g_testNode.reset();
			g_testActive = false;
		}

		std::string GetNodeName(const RE::NiAVObject* a_object)
		{
			const auto name = a_object->GetName();
			return name.empty() ? "<unnamed>" : std::string(name);
		}

		void CollectNodes(
			RE::NiAVObject* a_object,
			const std::string& a_parentPath,
			std::uint32_t a_depth)
		{
			if (!a_object || g_nodes.size() >= kMaxNodes || a_depth > kMaxTreeDepth) {
				return;
			}

			const auto name = GetNodeName(a_object);
			const auto path = a_parentPath.empty() ? name : a_parentPath + " / " + name;
			g_nodes.push_back({ RE::NiPointer<RE::NiAVObject>{ a_object }, name, path, a_depth });

			auto* node = a_object->IsNode();
			if (!node) {
				return;
			}

			for (std::uint16_t childIndex = 0; childIndex < node->children.end_index(); ++childIndex) {
				auto& child = node->children[childIndex];
				if (child && g_nodes.size() < kMaxNodes) {
					CollectNodes(child.get(), path + " [" + std::to_string(childIndex) + "]", a_depth + 1);
				}
			}
		}

		void PublishNodes()
		{
			std::lock_guard lock{ g_uiMutex };
			g_uiNodes.clear();
			g_uiNodes.reserve(g_nodes.size());
			for (const auto& entry : g_nodes) {
				g_uiNodes.push_back({ entry.name, entry.path, entry.depth });
			}
			g_uiSelected = g_selectedNode;
			g_uiTestActive = g_testActive;
		}

		void SetStatus(const std::string& a_status)
		{
			std::lock_guard lock{ g_uiMutex };
			g_uiStatus = a_status;
		}

		void ScanNodes()
		{
			g_nodes.clear();
			g_selectedNode = -1;

			auto* player = RuntimeAccess::GetPlayerCharacter();
			auto* root = player ? player->Get3D(true) : nullptr;
			auto* firstPerson3D = player ? player->firstPerson3D.get() : nullptr;
			logger::info(
				"Node scan roots: Get3D(true)=0x{:X} '{}', firstPerson3D=0x{:X} '{}', same={}",
				reinterpret_cast<std::uintptr_t>(root),
				root ? GetNodeName(root) : std::string("<null>"),
				reinterpret_cast<std::uintptr_t>(firstPerson3D),
				firstPerson3D ? GetNodeName(firstPerson3D) : std::string("<null>"),
				root == firstPerson3D);
			if (root) {
				CollectNodes(root, "Get3D(true)", 0);
			}

			SetStatus(g_nodes.empty()
					? "Get3D(true) returned no scene tree. Equip a weapon and scan again."
					: "Scan complete. Set angles, then apply a one-shot rotation.");
			logger::info("Node debug scan collected {} objects from Get3D(true)", g_nodes.size());
			spdlog::default_logger()->flush();
			PublishNodes();
		}

		void SelectNode(std::int32_t a_index);
		void ApplyTest(const RotationAngles& a_angles);

		bool BuildNodePath(
			RE::NiAVObject* a_root,
			RE::NiAVObject* a_target,
			std::string& a_path,
			std::uint32_t& a_depth)
		{
			std::vector<RE::NiAVObject*> chain;
			for (auto* current = a_target; current && chain.size() <= kMaxTreeDepth; current = current->parent) {
				chain.push_back(current);
				if (current == a_root) {
					break;
				}
			}
			if (chain.empty() || chain.back() != a_root) {
				return false;
			}

			std::reverse(chain.begin(), chain.end());
			a_path = GetNodeName(chain.front());
			a_depth = 0;
			for (std::size_t i = 1; i < chain.size(); ++i) {
				auto* parent = chain[i - 1]->IsNode();
				if (!parent) {
					return false;
				}
				std::uint16_t childIndex = 0;
				bool foundChild = false;
				for (; childIndex < parent->children.end_index(); ++childIndex) {
					if (parent->children[childIndex].get() == chain[i]) {
						foundChild = true;
						break;
					}
				}
				if (!foundChild) {
					return false;
				}
				a_path += " [" + std::to_string(childIndex) + "] / " + GetNodeName(chain[i]);
				++a_depth;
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

		void UpdateHelperRotation(bool a_aiming)
		{
			if (!a_aiming) {
				RestoreRotation();
				g_rotationRoot.reset();
				g_rotationAttempted = false;
				g_rotationNeedsApply = true;
				g_rotationWasPreviewing = false;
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
			const auto& settings = GetSettings();
			if (settings.pitch == 0.0F && settings.yaw == 0.0F && settings.roll == 0.0F) {
				RestoreRotation();
				g_rotationAttempted = false;
				g_rotationNeedsApply = false;
				return;
			}
			if (!root) {
				return;
			}
			static const RE::BSFixedString helperName{ kChestHelperName };
			if (g_testActive && g_testNode && root->GetObjectByName(helperName) == g_testNode.get()) {
				g_rotationAttempted = false;
				g_rotationNeedsApply = true;
				return;
			}
			if (!g_rotationNode && !g_rotationAttempted) {
				g_rotationAttempted = true;
				static const RE::BSFixedString chestName{ "Chest" };
				auto* chest = root->GetObjectByName(chestName);
				if (!chest) {
					g_rotationAttempted = false;
					SetStatus("Cannot rotate viewmodel: Chest was not found.");
					logger::warn("Cannot rotate viewmodel: Chest was not found");
					return;
				}
				auto* helper = GetOrInsertChestHelper(root, chest, chestName);
				if (!helper) {
					g_rotationAttempted = false;
					SetStatus("Cannot rotate viewmodel: Chest helper insertion failed.");
					return;
				}
				g_rotationNode = helper;
				g_rotationNeedsApply = true;
			}
			if (!g_rotationNode) {
				return;
			}
			if (!g_rotationNeedsApply) {
				return;
			}
			if (!g_rotationActive || !SameRotation(g_rotationNode->local.rotate, g_rotationLastWritten)) {
				g_rotationBaseline = g_rotationNode->local.rotate;
			}
			// The settings' yaw/roll/pitch drive the node's X/Y/Z axes respectively.
			const RotationAngles angles{ settings.yaw, settings.roll, settings.pitch };
			g_rotationLastWritten = AddRotation(g_rotationBaseline, angles);
			g_rotationNode->local.rotate = g_rotationLastWritten;
			g_rotationActive = true;
			g_rotationNeedsApply = false;
		}

		void ApplyToChestHelper(const RotationAngles& a_angles)
		{
			ScanNodes();

			auto* player = RuntimeAccess::GetPlayerCharacter();
			auto* root = player ? player->Get3D(true) : nullptr;
			if (!root) {
				SetStatus("Cannot find Chest: Get3D(true) returned no root.");
				return;
			}

			static const RE::BSFixedString kChestNodeName{ "Chest" };
			auto* chest = root->GetObjectByName(kChestNodeName);
			if (!chest) {
				SetStatus("GetObjectByName could not find Chest in Get3D(true).");
				logger::warn("Chest helper: Chest was not found under Get3D(true)");
				spdlog::default_logger()->flush();
				return;
			}

			auto* helper = GetOrInsertChestHelper(root, chest, kChestNodeName);
			if (!helper) {
				SetStatus("Could not insert or resolve the Chest helper.");
				return;
			}

			ScanNodes();
			auto entry = std::find_if(g_nodes.begin(), g_nodes.end(), [helper](const NodeEntry& a_node) {
				return a_node.object.get() == helper;
			});
			if (entry == g_nodes.end()) {
				std::string path;
				std::uint32_t depth = 0;
				if (!BuildNodePath(root, helper, path, depth)) {
					SetStatus("The Chest helper was created but its path could not be resolved.");
					return;
				}
				g_nodes.push_back({ RE::NiPointer<RE::NiAVObject>{ helper }, kChestHelperName, path, depth });
				entry = std::prev(g_nodes.end());
			}

			const auto nodeIndex = static_cast<std::int32_t>(std::distance(g_nodes.begin(), entry));
			SelectNode(nodeIndex);
			ApplyTest(a_angles);
			logger::info(
				"Selected Chest helper '{}' above Chest (0x{:X})",
				entry->path,
				reinterpret_cast<std::uintptr_t>(helper));
			spdlog::default_logger()->flush();
		}

		void SelectNode(std::int32_t a_index)
		{
			if (a_index < 0 || static_cast<std::size_t>(a_index) >= g_nodes.size()) {
				SetStatus("That node is no longer in the scan. Scan again.");
				return;
			}
			if (g_testActive && g_testNode.get() != g_nodes[a_index].object.get()) {
				RestoreTest();
			}
			g_selectedNode = a_index;
			SetStatus(g_nodes[a_index].path.c_str());
			PublishNodes();
		}

		void ApplyTest(const RotationAngles& a_angles)
		{
			if (g_selectedNode < 0 || static_cast<std::size_t>(g_selectedNode) >= g_nodes.size()) {
				SetStatus("Select a node first.");
				return;
			}

			auto* selected = g_nodes[g_selectedNode].object.get();
			if (!selected) {
				SetStatus("Selected node is no longer valid. Scan again.");
				return;
			}
			if (selected == g_rotationNode.get()) {
				RestoreRotation();
				g_rotationAttempted = false;
			}
			RestoreTest();
			g_testNode = g_nodes[g_selectedNode].object;
			g_testBaseline = selected->local.rotate;
			g_testLastWritten = AddRotation(g_testBaseline, a_angles);
			g_testActive = true;
			selected->local.rotate = g_testLastWritten;
			SetStatus("Applied the entered rotation once.");
			PublishNodes();
			logger::info("Testing node '{}' (0x{:X}) with x={:.2f}, y={:.2f}, z={:.2f} degrees",
				g_nodes[g_selectedNode].path,
				reinterpret_cast<std::uintptr_t>(selected),
				a_angles.x,
				a_angles.y,
				a_angles.z);
			spdlog::default_logger()->flush();
		}

		void ProcessPendingCommands();

		void ScheduleGameTask()
		{
			if (const auto* task = F4SE::GetTaskInterface()) {
				if (!g_previewTaskPending.exchange(true)) {
					task->AddTask([] {
						g_previewTaskPending = false;
						ProcessPendingCommands();
						UpdateHelperRotation(IsPlayerAiming());
					});
				}
			} else {
				SetStatus("F4SE task interface unavailable; settings cannot be applied while controls are blocked.");
				logger::error("Cannot schedule UI actions: F4SE task interface unavailable");
			}
		}

		void QueueCommand(const Command& a_command)
		{
			{
				std::lock_guard lock{ g_uiMutex };
				g_commands.push_back(a_command);
			}
			ScheduleGameTask();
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
			SetSettings(a_settings);
			RefreshZoomSettings();
			RefreshModelFov();
			g_rotationNeedsApply = true;
			SetStatus("Settings applied. Use Save to keep changes.");
			return true;
		}

		void PublishProfiles(bool a_settingsChanged = false)
		{
			auto profiles = ListProfiles();
			std::lock_guard lock{ g_uiMutex };
			g_uiProfiles = std::move(profiles);
			g_uiActiveProfile = GetActiveProfile();
			g_uiProfileGeneration = g_profileGeneration;
			if (a_settingsChanged) {
				g_pendingUiSettings = GetSettings();
				g_hasPendingUiSettings = true;
			}
		}

		struct UiProfile
		{
			std::string name;
			std::uint64_t generation;
		};

		UiProfile SyncUiSettings()
		{
			std::lock_guard lock{ g_uiMutex };
			if (g_hasPendingUiSettings) {
				g_uiSettings = g_pendingUiSettings;
				g_hasPendingUiSettings = false;
			}
			return { g_uiActiveProfile, g_uiProfileGeneration };
		}

		bool ActivateLoadedProfile(const std::string& a_name, const Settings& a_settings)
		{
			if (!CanApplyZoomSettings(a_settings)) {
				SetStatus("Profile exceeds the current weapon's numeric range; it was not loaded.");
				return false;
			}
			if (!ActivateProfile(a_name, a_settings)) {
				SetStatus("Could not remember the active profile; it was not loaded. Check the log.");
				return false;
			}
			++g_profileGeneration;
			RefreshZoomSettings();
			RefreshModelFov();
			g_rotationNeedsApply = true;
			PublishProfiles(true);
			return true;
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
			const auto profiles = ListProfiles();
			if (profiles.empty()) {
				SetStatus("No profiles saved yet.");
				return;
			}
			const auto found = std::find(profiles.begin(), profiles.end(), GetActiveProfile());
			const auto next = found == profiles.end() || found + 1 == profiles.end() ? profiles.begin() : found + 1;
			if (SameProfileName(*next, GetActiveProfile())) {
				SetStatus("No other profile to switch to.");
				return;
			}
			LoadProfileByName(*next);
		}

		void RunCommand(const Command& a_command)
		{
			switch (a_command.type) {
			case CommandType::kScan:
				ScanNodes();
				break;
			case CommandType::kSelect:
				SelectNode(a_command.index);
				break;
			case CommandType::kApply:
				if (AnglesInRange(a_command.angles)) {
					ApplyTest(a_command.angles);
				} else {
					SetStatus("Enter pitch, yaw, and roll from -180 to 180 degrees.");
				}
				break;
			case CommandType::kInsertHelper:
				if (AnglesInRange(a_command.angles)) {
					ApplyToChestHelper(a_command.angles);
				} else {
					SetStatus("Enter pitch, yaw, and roll from -180 to 180 degrees.");
				}
				break;
			case CommandType::kRestore:
				RestoreTest();
				SetStatus("Test rotation restored where possible; the helper remains as an identity pass-through.");
				PublishNodes();
				break;
			case CommandType::kSettings:
				if (a_command.sourceGeneration == g_profileGeneration &&
					SameProfileName(a_command.sourceProfile, GetActiveProfile())) {
					ApplySettings(a_command.settings);
				} else {
					SetStatus("Profile changed before the edit was applied; edit the active profile again.");
				}
				break;
			case CommandType::kLoadProfile:
				LoadProfileByName(a_command.name);
				break;
			case CommandType::kCycleProfile:
				CycleProfile();
				break;
			case CommandType::kCreateProfile:
			case CommandType::kDuplicateProfile: {
				const bool duplicate = a_command.type == CommandType::kDuplicateProfile;
				const Settings newSettings = duplicate ? a_command.settings : Settings{};
				if (!ValidProfileName(a_command.name)) {
					SetStatus("Profile names may use letters, digits, spaces, '-' and '_' (up to 64 characters).");
				} else if (duplicate && (a_command.sourceGeneration != g_profileGeneration ||
							   !SameProfileName(a_command.sourceProfile, GetActiveProfile()))) {
					SetStatus("Profile changed before duplication; try again.");
				} else if (!ValidSettings(newSettings) || !CanApplyZoomSettings(newSettings)) {
					SetStatus("Settings are invalid for the current weapon; profile was not created.");
				} else if (CreateProfile(a_command.name, newSettings)) {
					if (ActivateLoadedProfile(a_command.name, newSettings)) {
						SetStatus("Created and loaded profile '" + a_command.name + "'.");
					} else {
						SetStatus("Profile was created, but could not be activated. Check the log.");
					}
					PublishProfiles();
				} else {
					SetStatus("Could not create profile '" + a_command.name + "'. Use a unique name and check the log.");
				}
				break;
			}
			case CommandType::kSaveProfile:
				if (a_command.sourceGeneration != g_profileGeneration ||
					!SameProfileName(a_command.sourceProfile, GetActiveProfile())) {
					SetStatus("Profile changed before saving; try again.");
				} else if (!ValidSettings(a_command.settings) || !CanApplyZoomSettings(a_command.settings)) {
					SetStatus("Settings are invalid for the current weapon; profile was not saved.");
				} else if (SaveProfile(a_command.name, a_command.settings)) {
					SetStatus("Saved profile '" + ProfileDisplayName(a_command.name) + "'.");
				} else {
					SetStatus("Could not save profile '" + ProfileDisplayName(a_command.name) + "'. Check the log.");
				}
				break;
			case CommandType::kDeleteProfile:
				if (SameProfileName(a_command.name, kMasterProfile)) {
					SetStatus("Default cannot be deleted.");
					break;
				}
				if (SameProfileName(a_command.name, GetActiveProfile()) && !LoadProfileByName(kMasterProfile)) {
					SetStatus("Could not switch to Default; profile was not deleted. Check the log.");
					break;
				}
				if (DeleteProfile(a_command.name)) {
					SetStatus("Deleted profile '" + a_command.name + "'.");
				} else {
					SetStatus("Could not delete profile '" + a_command.name + "'.");
				}
				PublishProfiles();
				break;
			}
		}

		void ProcessPendingCommands()
		{
			std::vector<Command> commands;
			{
				std::lock_guard lock{ g_uiMutex };
				commands.swap(g_commands);
			}
			for (const auto& command : commands) {
				RunCommand(command);
			}
		}

		void __stdcall RenderContent()
		{
			SyncUiSettings();
			std::vector<UiNode> nodes;
			std::string status;
			std::int32_t selected;
			bool testActive;
			{
				std::lock_guard lock{ g_uiMutex };
				nodes = g_uiNodes;
				status = g_uiStatus;
				selected = g_uiSelected;
				testActive = g_uiTestActive;
			}

			if (ImGuiMCP::Button("Scan")) {
				QueueCommand({ CommandType::kScan });
			}
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Restore")) {
				QueueCommand({ CommandType::kRestore });
			}
			ImGuiMCP::SameLine();
			ImGuiMCP::Text("%s", testActive ? "Test rotation active" : "No test rotation");

			ImGuiMCP::Separator();
			const RotationAngles angles{ g_uiSettings.yaw, g_uiSettings.roll, g_uiSettings.pitch };
			ImGuiMCP::Text("Uses the angles from Settings.");
			if (ImGuiMCP::Button("Apply To Selected")) {
				QueueCommand({ CommandType::kApply, -1, angles });
			}
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Insert Chest Helper + Apply")) {
				QueueCommand({ CommandType::kInsertHelper, -1, angles });
			}

			ImGuiMCP::Separator();
			ImGuiMCP::TextWrapped("%s", status.empty() ? "Press Scan to read the first-person scene." : status.c_str());
			ImGuiMCP::Separator();

			if (ImGuiMCP::BeginChild("##FineZoom3Nodes", ImGuiMCP::ImVec2{ 0.0F, 0.0F }, ImGuiMCP::ImGuiChildFlags_Border, 0)) {
				for (std::size_t index = 0; index < nodes.size(); ++index) {
					const auto& node = nodes[index];
					const std::string label =
						std::string(node.depth * 2, ' ') + node.name + "##" + std::to_string(index);
					if (ImGuiMCP::Selectable(label.c_str(), static_cast<std::int32_t>(index) == selected)) {
						QueueCommand({ CommandType::kSelect, static_cast<std::int32_t>(index) });
					}
				}
			}
			ImGuiMCP::EndChild();
		}

		void RenderProfiles(const UiProfile& a_active)
		{
			static char nameBuffer[65]{};
			static std::string suggestedName;

			std::vector<std::string> profiles;
			{
				std::lock_guard lock{ g_uiMutex };
				profiles = g_uiProfiles;
			}

			const auto nextName = NextProfileName(profiles);
			if (suggestedName.empty() || (nameBuffer == suggestedName && nextName != suggestedName)) {
				std::snprintf(nameBuffer, sizeof(nameBuffer), "%s", nextName.c_str());
				suggestedName = nextName;
			}

			const auto activeLabel = ProfileDisplayName(a_active.name);
			if (ImGuiMCP::BeginCombo("Profile##ProfileList", activeLabel.c_str(), 0)) {
				for (const auto& profile : profiles) {
					const auto label = ProfileDisplayName(profile);
					if (ImGuiMCP::Selectable(label.c_str(), profile == a_active.name, 0, ImGuiMCP::ImVec2{ 0.0F, 0.0F }) &&
						!SameProfileName(profile, a_active.name)) {
						QueueCommand({ CommandType::kLoadProfile, -1, {}, {}, profile });
					}
				}
				ImGuiMCP::EndCombo();
			}
			ImGuiMCP::BeginDisabled(SameProfileName(a_active.name, kMasterProfile));
			if (ImGuiMCP::Button("Delete") && !a_active.name.empty()) {
				QueueCommand({ CommandType::kDeleteProfile, -1, {}, {}, a_active.name });
			}
			ImGuiMCP::EndDisabled();
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Save") && !a_active.name.empty()) {
				if (ValidSettings(g_uiSettings)) {
					QueueCommand({ CommandType::kSaveProfile, -1, {}, g_uiSettings, a_active.name, a_active.name, a_active.generation });
				} else {
					SetStatus("Invalid settings; profile was not saved.");
				}
			}
			ImGuiMCP::InputText("Name##ProfileName", nameBuffer, sizeof(nameBuffer), 0, nullptr, nullptr);
			if (ImGuiMCP::Button("Create new profile")) {
				QueueCommand({ CommandType::kCreateProfile, -1, {}, {}, nameBuffer });
			}
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Duplicate current profile")) {
				if (ValidSettings(g_uiSettings)) {
					QueueCommand({ CommandType::kDuplicateProfile, -1, {}, g_uiSettings, nameBuffer, a_active.name, a_active.generation });
				} else {
					SetStatus("Invalid settings; profile was not duplicated.");
				}
			}
			ImGuiMCP::TextWrapped("Changes are not saved automatically. Save before switching profiles.");
			ImGuiMCP::Separator();
		}

		void __stdcall RenderSettings()
		{
			const auto active = SyncUiSettings();
			RenderProfiles(active);
			bool changed = false;
			changed |= ImGuiMCP::Checkbox("Static optics", &g_uiSettings.staticOptics);
			changed |= ImGuiMCP::Checkbox("See Through Scopes", &g_uiSettings.seeThroughScopes);
			ImGuiMCP::TextWrapped("Live STS switching is experimental; re-aim if it does not take effect.");
			changed |= ImGuiMCP::InputFloat("Multiplier step", &g_uiSettings.zoomStep, 0.1F, 1.0F, "%.3f");
			changed |= ImGuiMCP::Checkbox("Absolute zoom limits", &g_uiSettings.absoluteZoomLimits);
			changed |= ImGuiMCP::InputFloat(g_uiSettings.absoluteZoomLimits ? "Minimum zoom multiplier" : "Minimum zoom ratio",
				&g_uiSettings.minZoomRatio, 0.1F, 1.0F, "%.3f");
			changed |= ImGuiMCP::InputFloat(g_uiSettings.absoluteZoomLimits ? "Maximum zoom multiplier" : "Maximum zoom ratio",
				&g_uiSettings.maxZoomRatio, 0.1F, 1.0F, "%.3f");
			ImGuiMCP::TextWrapped(g_uiSettings.absoluteZoomLimits ?
				"Limits are absolute weapon zoom multipliers." :
				"Zoom ratios are relative to the weapon's original multiplier.");
			ImGuiMCP::Separator();
			changed |= ImGuiMCP::InputFloat("Camera offset X", &g_uiSettings.offsetX, 0.1F, 1.0F, "%.3f");
			changed |= ImGuiMCP::InputFloat("Camera offset Y", &g_uiSettings.offsetY, 0.1F, 1.0F, "%.3f");
			changed |= ImGuiMCP::InputFloat("Camera offset Z", &g_uiSettings.offsetZ, 0.1F, 1.0F, "%.3f");
			ImGuiMCP::TextWrapped("Offsets are added to the weapon's original camera offset while aiming.");
			ImGuiMCP::Separator();
			changed |= ImGuiMCP::InputFloat("Yaw", &g_uiSettings.yaw, 1.0F, 10.0F, "%.1f");
			changed |= ImGuiMCP::InputFloat("Pitch", &g_uiSettings.pitch, 1.0F, 10.0F, "%.1f");
			changed |= ImGuiMCP::InputFloat("Roll", &g_uiSettings.roll, 1.0F, 10.0F, "%.1f");
			if (changed && ValidSettings(g_uiSettings)) {
				QueueCommand({ CommandType::kSettings, -1, {}, g_uiSettings, {}, active.name, active.generation });
			}
			if (!ValidSettings(g_uiSettings)) {
				ImGuiMCP::TextWrapped("Step and zoom limits must be positive, maximum must be at least minimum, and angles must be between -180 and 180.");
			}
			std::string status;
			{
				std::lock_guard lock{ g_uiMutex };
				status = g_uiStatus;
			}
			if (!status.empty()) {
				ImGuiMCP::TextWrapped("%s", status.c_str());
			}
			if (ImGuiMCP::Button("Open Node Debugger") && g_window) {
				if (g_settingsWindow) {
					g_settingsWindow->IsOpen = false;
				}
				g_window->IsOpen = true;
				QueueCommand({ CommandType::kScan });
			}
			if (g_settingsWindow && g_settingsWindow->IsOpen.load()) {
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Close")) {
					g_settingsWindow->IsOpen = false;
					ScheduleGameTask();
				}
			}
		}

		void __stdcall RenderSettingsWindow()
		{
			ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2{ 500.0F, 600.0F }, ImGuiMCP::ImGuiCond_FirstUseEver);
			bool open = true;
			if (ImGuiMCP::Begin("Scroll Zoom ReFined Settings##ScrollZoomSettings", &open, 0)) {
				RenderSettings();
			}
			ImGuiMCP::End();
			if (!open && g_settingsWindow) {
				g_settingsWindow->IsOpen = false;
			}
			ScheduleGameTask();
		}

		void RenderHotkeyPicker(const char* a_title, const char* a_id, bool a_allowMouse = false)
		{
			ImGuiMCP::PushID(a_id);
			ImGuiMCP::Text("%s", a_title);
			const auto currentKey = F4SEMenuFramework::Hotkeys::GetBinding(a_id);
			auto currentMods = F4SEMenuFramework::Hotkeys::GetModifiers(a_id);
			const char* preview = "UNKNOWN";
			for (const auto& option : kKeyOptions) {
				if (option.code == currentKey) {
					preview = option.name;
					break;
				}
			}

			bool modsChanged = false;
			const auto modifierBox = [&](const char* a_label, unsigned int a_mask) {
				bool enabled = (currentMods & a_mask) != 0;
				if (ImGuiMCP::Checkbox(a_label, &enabled)) {
					currentMods = enabled ? (currentMods | a_mask) : (currentMods & ~a_mask);
					modsChanged = true;
				}
				ImGuiMCP::SameLine();
			};
			modifierBox("Ctrl", HotkeyMod::Ctrl);
			modifierBox("Shift", HotkeyMod::Shift);
			modifierBox("Alt", HotkeyMod::Alt);
			ImGuiMCP::NewLine();

			auto newKey = currentKey;
			if (ImGuiMCP::BeginCombo("Key##SettingsHotkey", preview, 0)) {
				for (const auto& option : kKeyOptions) {
					if (option.code == 0 || (option.code >= 256 &&
							(!a_allowMouse || (option.code != DIK::Mouse4 && option.code != DIK::Mouse5)))) {
						continue;
					}
					if (ImGuiMCP::Selectable(option.name, option.code == currentKey, 0, ImGuiMCP::ImVec2{ 0.0F, 0.0F })) {
						newKey = option.code;
						modsChanged = true;
					}
				}
				ImGuiMCP::EndCombo();
			}

			if (modsChanged) {
				if (F4SEMenuFramework::Hotkeys::HasConflictWithModifiers(newKey, currentMods, a_id)) {
					ImGuiMCP::TextWrapped("That key is already bound by another hotkey; the binding was not changed.");
				} else {
					F4SEMenuFramework::Hotkeys::SetBindingWithModifiers(a_id, newKey, currentMods);
				}
			}
			ImGuiMCP::PopID();
		}

		void __stdcall RenderSettingsSection()
		{
			if (ImGuiMCP::Button("Open Settings") && g_settingsWindow) {
				g_settingsWindow->IsOpen = true;
				ScheduleGameTask();
			}

			ImGuiMCP::Separator();
			RenderHotkeyPicker("Open settings key", kSettingsHotkeyId);
			ImGuiMCP::Separator();
			RenderHotkeyPicker("Next profile key", kProfileHotkeyId, true);
			ImGuiMCP::TextWrapped("Mouse 4/5 bindings may also trigger the game's assigned actions.");
			ImGuiMCP::TextWrapped("Bindings are saved by F4SE Menu Framework.");
		}

		void __stdcall RenderWindow()
		{
			auto* viewport = ImGuiMCP::GetMainViewport();
			ImGuiMCP::SetNextWindowPos(
				ImGuiMCP::ImVec2{ viewport->Pos.x + viewport->Size.x - viewport->Size.x * 0.3F - 20.0F,
					viewport->Pos.y + 20.0F },
				ImGuiMCP::ImGuiCond_FirstUseEver,
				ImGuiMCP::ImVec2{ 0.0F, 0.0F });
			ImGuiMCP::SetNextWindowSize(
				ImGuiMCP::ImVec2{ viewport->Size.x * 0.3F, viewport->Size.y * 0.6F },
				ImGuiMCP::ImGuiCond_FirstUseEver);

			bool open = true;
			ImGuiMCP::Begin("Scroll Zoom ReFined Node Debugger##FineZoom3", &open, 0);
			RenderContent();
			ImGuiMCP::End();
			if (!open && g_window) {
				g_window->IsOpen = false;
			}
		}

		void __stdcall OnHotkey()
		{
			if (!g_settingsWindow) {
				return;
			}
			g_settingsWindow->IsOpen = !g_settingsWindow->IsOpen.load();
			ScheduleGameTask();
		}

		void __stdcall OnProfileHotkey()
		{
			QueueCommand({ CommandType::kCycleProfile });
		}
	}

	void Register()
	{
		if (!F4SEMenuFramework::IsInstalled()) {
			logger::warn("F4SE Menu Framework is not loaded; the in-game node debugger is disabled");
			spdlog::default_logger()->flush();
			return;
		}

		F4SEMenuFramework::SetSection("Scroll Zoom ReFined");
		g_uiSettings = GetSettings();
		F4SEMenuFramework::AddSectionItem("Settings", RenderSettingsSection);
		F4SEMenuFramework::AddSectionItem("Node Debugger", RenderContent);
		g_window = F4SEMenuFramework::AddWindow(RenderWindow, true);
		g_settingsWindow = F4SEMenuFramework::AddWindow(RenderSettingsWindow, true);
		if (!g_window || !g_settingsWindow) {
			logger::error("Failed to create one or more Scroll Zoom ReFined windows");
		}
		if (F4SEMenuFramework::Hotkeys::Register(kSettingsHotkeyId, DIK::F6, OnHotkey) < 0) {
			logger::error("Failed to register Scroll Zoom ReFined settings hotkey");
		}
		if (F4SEMenuFramework::Hotkeys::Register(kProfileHotkeyId, DIK::F7, OnProfileHotkey) < 0) {
			logger::error("Failed to register Scroll Zoom ReFined profile hotkey");
		}
		PublishProfiles();
		logger::info("Registered Scroll Zoom ReFined node debugger with F4SE Menu Framework");
		spdlog::default_logger()->flush();
	}

	void ProcessPending()
	{
		ProcessPendingCommands();
	}

	void UpdateRotation(bool a_aiming)
	{
		UpdateHelperRotation(a_aiming);
	}

	void Reset()
	{
		{
			std::lock_guard lock{ g_uiMutex };
			g_commands.clear();
		}
		RestoreTest();
		UpdateHelperRotation(false);
		g_nodes.clear();
		g_selectedNode = -1;
		PublishNodes();
		SetStatus("Scene reset. Press Scan after loading.");
		if (g_window) {
			g_window->IsOpen = false;
		}
		if (g_settingsWindow) {
			g_settingsWindow->IsOpen = false;
		}
	}

}
