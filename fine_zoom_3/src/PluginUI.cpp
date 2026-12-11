#include "PluginUI.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <format>
#include <mutex>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "RuntimeAccess.h"
#include "ProfileRules.h"
#include "Settings.h"
#include "WeaponRulesRuntime.h"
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
			kCycleProfile,
			kRefreshFormCatalog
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
		std::vector<std::string> g_uiWinners;
		bool g_uiWeaponAvailable{ false };
		std::string g_uiActiveProfile;
		std::string g_uiRunningProfile;
		std::uint64_t g_uiProfileGeneration{ 0 };
		std::uint64_t g_profileGeneration{ 0 };
		std::string g_editProfile;
		std::optional<WeaponForProfile> g_equippedProfileWeapon;
		std::atomic<bool> g_weaponRefreshPending{ false };
		std::atomic<bool> g_gameSessionActive{ false };
		std::shared_ptr<const std::vector<SearchableProfileForm>> g_uiFormCatalog;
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
		void ProcessWeaponEvents();

		void ScheduleGameTask()
		{
			if (const auto* task = F4SE::GetTaskInterface()) {
				if (!g_previewTaskPending.exchange(true)) {
					task->AddTask([] {
						g_previewTaskPending = false;
						ProcessPendingCommands();
						ProcessWeaponEvents();
						UpdateHelperRotation(IsAimPoseActive(), CurrentAimPose());
					});
				}
			} else {
				SetStatus("F4SE task interface unavailable; settings cannot be applied while controls are blocked.");
				logger::error("Cannot schedule UI actions: F4SE task interface unavailable");
			}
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
			if (a_settings.rememberZoomLevel != GetSettings().rememberZoomLevel) {
				SetRememberZoomLevel(a_settings.rememberZoomLevel);
			}
			SetSettings(a_settings);
			RefreshZoomSettings();
			RefreshModelFov();
			g_rotationNeedsApply = true;
			SetStatus("Settings applied. Use Save to keep changes.");
			return true;
		}

		bool ReadLayerCandidates(std::vector<ProfileCandidate>& a_candidates);

		void PublishProfiles(bool a_settingsChanged = false, const Settings* a_editorSettings = nullptr)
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
			g_uiActiveProfile = g_editProfile.empty() ? GetActiveProfile() : g_editProfile;
			g_uiRunningProfile = GetActiveProfile();
			g_uiProfileGeneration = g_profileGeneration;
			if (a_settingsChanged) {
				g_pendingUiSettings = a_editorSettings ? *a_editorSettings : GetSettings();
				g_hasPendingUiSettings = true;
			}
		}

		struct UiProfile
		{
			std::string name;
			std::uint64_t generation;
			bool active;
		};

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
			const bool profileChanged = !SameProfileName(GetActiveProfile(), a_name);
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
			g_rotationNeedsApply = true;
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
				if (SameProfileName(name, GetActiveProfile())) {
					settings = GetSettings();
				} else if (!LoadProfile(name, settings)) {
					SetStatus("Could not read profile '" + ProfileDisplayName(name) + "'. Check the log.");
					return false;
				}
				a_candidates.push_back({ name, { settings.layer, settings.priority, settings.weaponRules, settings.powerArmorOnly } });
			}
			return true;
		}

		void EditProfileByName(const std::string& a_name)
		{
			Settings loaded;
			if (SameProfileName(a_name, GetActiveProfile())) {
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
			if (SameProfileName(next, GetActiveProfile())) {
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
					SetStatus("Power armor is required; built-in defaults are active.");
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
					SetStatus("No profile matches; built-in defaults are active.");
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
					SameProfileName(a_command.sourceProfile, g_editProfile)) {
					if (SameProfileName(g_editProfile, GetActiveProfile())) {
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
				break;
			case CommandType::kLoadProfile:
				{
					UpdateWeaponProfile(true);
					std::vector<ProfileCandidate> profiles;
					if (!ReadLayerCandidates(profiles)) {
						break;
					}
					const auto winners = g_equippedProfileWeapon ?
						WinningProfileLayers(profiles, *g_equippedProfileWeapon) : std::vector<ProfileCandidate>{};
					const auto selected = std::find_if(winners.begin(), winners.end(), [&](const auto& candidate) {
						return SameProfileName(candidate.name, a_command.name);
					});
					if (selected != winners.end()) {
						if (SameProfileName(a_command.name, GetActiveProfile())) {
							EditProfileByName(a_command.name);
						} else {
							LoadProfileByName(a_command.name);
						}
					} else {
						EditProfileByName(a_command.name);
					}
				}
				break;
			case CommandType::kCycleProfile:
				UpdateWeaponProfile(true);
				CycleProfile();
				break;
			case CommandType::kRefreshFormCatalog: {
				auto catalog = std::make_shared<const std::vector<SearchableProfileForm>>(ReadProfileFormCatalog());
				if (catalog->empty()) {
					SetStatus("Could not read game records. Open settings after loading a game and retry.");
					logger::error("Cannot build weapon rule catalog: no game records available");
				}
				std::lock_guard lock{ g_uiMutex };
				g_uiFormCatalog = std::move(catalog);
				break;
			}
			case CommandType::kCreateProfile:
			case CommandType::kDuplicateProfile: {
				const bool duplicate = a_command.type == CommandType::kDuplicateProfile;
				Settings newSettings = duplicate ? a_command.settings : Settings{};
				if (!ValidProfileName(a_command.name)) {
					SetStatus("Profile names may use letters, digits, spaces, '-' and '_' (up to 64 characters).");
				} else if (duplicate && (a_command.sourceGeneration != g_profileGeneration ||
							   !SameProfileName(a_command.sourceProfile, g_editProfile))) {
					SetStatus("Profile changed before duplication; try again.");
				} else if (!ValidSettings(newSettings)) {
					SetStatus("Settings are invalid for the current weapon; profile was not created.");
				} else {
					if (CreateProfile(a_command.name, newSettings)) {
						if (GetActiveProfile().empty()) {
							if (!ActivateLoadedProfile(a_command.name, newSettings)) {
								SetStatus("Profile was created, but could not be activated. Check the log.");
								PublishProfiles();
								break;
							}
						} else {
							EditProfileByName(a_command.name);
						}
						SetStatus("Created profile '" + a_command.name + "'.");
						PublishProfiles();
					} else {
						SetStatus("Could not create profile '" + a_command.name + "'. Use a unique name and check the log.");
					}
				}
				break;
			}
			case CommandType::kSaveProfile:
			{
				Settings savedSettings;
				if (a_command.sourceGeneration != g_profileGeneration ||
					!SameProfileName(a_command.sourceProfile, g_editProfile)) {
					SetStatus("Profile changed before saving; try again.");
				} else if (!ValidSettings(a_command.settings) ||
					(SameProfileName(a_command.name, GetActiveProfile()) && !CanApplyZoomSettings(a_command.settings))) {
					SetStatus("Settings are invalid for the current weapon; profile was not saved.");
				} else if (!LoadProfile(a_command.name, savedSettings)) {
					SetStatus("Could not read profile before saving. Check the log.");
				} else if (SaveProfile(a_command.name, a_command.settings)) {
					if (SameProfileName(a_command.name, GetActiveProfile())) {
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
				break;
			}
			case CommandType::kDeleteProfile: {
				bool switchedFromDeleted = false;
				if (SameProfileName(a_command.name, GetActiveProfile())) {
					std::vector<ProfileCandidate> profiles;
					if (!ReadLayerCandidates(profiles)) {
						break;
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
						break;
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
				break;
			}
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

		bool RenderWeaponRules(const UiProfile& a_active)
		{
			static char search[128]{};
			static int kind = 0;
			static int selectedRule = -1;
			static int selectedAttachment = -1;
			static std::uint64_t lastGeneration = std::numeric_limits<std::uint64_t>::max();
			static bool requestedCatalog = false;
			if (lastGeneration != a_active.generation) {
				lastGeneration = a_active.generation;
				selectedRule = -1;
				selectedAttachment = -1;
			}
			if (!requestedCatalog) {
				requestedCatalog = true;
				QueueCommand({ CommandType::kRefreshFormCatalog });
			}
			std::shared_ptr<const std::vector<SearchableProfileForm>> catalog;
			{
				std::lock_guard lock{ g_uiMutex };
				catalog = g_uiFormCatalog;
			}
			const auto formLabel = [&](const ProfileForm& form, bool weapon) {
				if (catalog) {
					const auto found = std::find_if(catalog->begin(), catalog->end(), [&](const auto& entry) {
						return entry.weapon == weapon && SameProfileForm(entry.form, form);
					});
					if (found != catalog->end()) {
						return found->label;
					}
				}
				return std::format("{} | {:06X}", form.plugin, form.localId);
			};
			bool changed = false;
			auto& rules = g_uiSettings.weaponRules;
			if (selectedRule >= static_cast<int>(rules.size())) {
				selectedRule = -1;
				selectedAttachment = -1;
			}
			ImGuiMCP::Separator();
			ImGuiMCP::Text("Weapon rules");
			ImGuiMCP::TextWrapped("A profile without rules matches every weapon. A rule requires its weapon and all listed attachments.");
			ImGuiMCP::BeginDisabled(a_active.name.empty());
			if (ImGuiMCP::BeginListBox("##WeaponRules", ImGuiMCP::ImVec2{ -1.0F, 110.0F })) {
				for (std::size_t i = 0; i < rules.size(); ++i) {
					const auto label = formLabel(rules[i].weapon, true) + "##Rule" + std::to_string(i);
					if (ImGuiMCP::Selectable(label.c_str(), selectedRule == static_cast<int>(i))) {
						selectedRule = static_cast<int>(i);
						selectedAttachment = -1;
					}
				}
				ImGuiMCP::EndListBox();
			}
			ImGuiMCP::BeginDisabled(selectedRule < 0);
			if (ImGuiMCP::Button("Remove weapon rule")) {
				rules.erase(rules.begin() + selectedRule);
				selectedRule = -1;
				selectedAttachment = -1;
				changed = true;
			}
			ImGuiMCP::EndDisabled();
			if (selectedRule >= 0) {
				auto& attachments = rules[selectedRule].attachments;
				if (selectedAttachment >= static_cast<int>(attachments.size())) {
					selectedAttachment = -1;
				}
				ImGuiMCP::Text("Required attachments");
				if (ImGuiMCP::BeginListBox("##RequiredAttachments", ImGuiMCP::ImVec2{ -1.0F, 100.0F })) {
					for (std::size_t i = 0; i < attachments.size(); ++i) {
						const auto label = formLabel(attachments[i], false) + "##Attachment" + std::to_string(i);
						if (ImGuiMCP::Selectable(label.c_str(), selectedAttachment == static_cast<int>(i))) {
							selectedAttachment = static_cast<int>(i);
						}
					}
					ImGuiMCP::EndListBox();
				}
				ImGuiMCP::BeginDisabled(selectedAttachment < 0);
				if (ImGuiMCP::Button("Remove attachment")) {
					attachments.erase(attachments.begin() + selectedAttachment);
					selectedAttachment = -1;
					changed = true;
				}
				ImGuiMCP::EndDisabled();
			}
			const char* kinds[] = { "Weapons", "Attachments" };
			if (ImGuiMCP::BeginCombo("Search type", kinds[kind], 0)) {
				for (int i = 0; i < 2; ++i) {
					if (ImGuiMCP::Selectable(kinds[i], i == kind)) {
						kind = i;
					}
				}
				ImGuiMCP::EndCombo();
			}
			ImGuiMCP::InputText("Search##RuleSearch", search, sizeof(search), 0, nullptr, nullptr);
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Refresh records")) {
				QueueCommand({ CommandType::kRefreshFormCatalog });
			}
			ImGuiMCP::TextWrapped(kind == 1 && selectedRule < 0 ?
				"Select a weapon rule before adding attachments." :
				"Search by name, editor ID, plugin or hexadecimal local form ID; select a result to add it.");
			ImGuiMCP::TextWrapped("Enter at least two characters. Showing up to 100 matches.");
			const std::string query{ search };
			const auto containsInsensitive = [](const std::string& value, const std::string& needle) {
				return std::search(value.begin(), value.end(), needle.begin(), needle.end(), [](unsigned char a, unsigned char b) {
					return std::tolower(a) == std::tolower(b);
				}) != value.end();
			};
			static std::shared_ptr<const std::vector<SearchableProfileForm>> searchedCatalog;
			static std::string lastSearch;
			static int lastKind = -1;
			static std::vector<std::size_t> searchResults;
			if (catalog != searchedCatalog || query != lastSearch || kind != lastKind) {
				searchedCatalog = catalog;
				lastSearch = query;
				lastKind = kind;
				searchResults.clear();
				if (catalog && query.size() >= 2) {
					for (std::size_t i = 0; i < catalog->size() && searchResults.size() < 100; ++i) {
						const auto& entry = (*catalog)[i];
						if (entry.weapon == (kind == 0) && containsInsensitive(entry.label, query)) {
							searchResults.push_back(i);
						}
					}
				}
			}
			ImGuiMCP::BeginDisabled(query.size() < 2 || (kind == 1 && selectedRule < 0));
			if (ImGuiMCP::BeginListBox("##RuleSearchResults", ImGuiMCP::ImVec2{ -1.0F, 180.0F })) {
				if (catalog) {
					for (const auto i : searchResults) {
						const auto& entry = (*catalog)[i];
						if (ImGuiMCP::Selectable(entry.label.c_str(), false)) {
							if (kind == 0) {
								rules.push_back({ entry.form, {} });
								selectedRule = static_cast<int>(rules.size()) - 1;
								selectedAttachment = -1;
								changed = true;
							} else if (selectedRule >= 0) {
								auto& attachments = rules[selectedRule].attachments;
								if (std::none_of(attachments.begin(), attachments.end(), [&](const auto& attachment) {
										return SameProfileForm(attachment, entry.form);
									})) {
									attachments.push_back(entry.form);
									changed = true;
								}
							}
						}
					}
				}
				ImGuiMCP::EndListBox();
			}
			ImGuiMCP::EndDisabled();
			ImGuiMCP::EndDisabled();
			return changed;
		}

		bool RenderProfiles(const UiProfile& a_active)
		{
			static char nameBuffer[65]{};
			static std::string suggestedName;
			static int filter = 0;

			std::vector<std::string> profiles;
			std::vector<std::string> winners;
			bool weaponAvailable;
			{
				std::lock_guard lock{ g_uiMutex };
				profiles = g_uiProfiles;
				winners = g_uiWinners;
				weaponAvailable = g_uiWeaponAvailable;
			}

			const auto nextName = NextProfileName(profiles);
			if (suggestedName.empty() || (nameBuffer == suggestedName && nextName != suggestedName)) {
				std::snprintf(nameBuffer, sizeof(nameBuffer), "%s", nextName.c_str());
				suggestedName = nextName;
			}

			if (!weaponAvailable) {
				ImGuiMCP::TextWrapped("No equipped weapon available for rule matching. Check the log if a weapon is equipped.");
			}
			const char* filterNames[] = { "All profiles", "Active profiles", "Inactive profiles" };
			if (ImGuiMCP::BeginCombo("Filter##ProfileFilter", filterNames[filter], 0)) {
				for (int i = 0; i < 3; ++i) {
					if (ImGuiMCP::Selectable(filterNames[i], filter == i)) {
						filter = i;
					}
				}
				ImGuiMCP::EndCombo();
			}
			if (ImGuiMCP::BeginListBox("##ProfileList", ImGuiMCP::ImVec2{ -1.0F, 250.0F })) {
				for (const auto& profile : profiles) {
					const bool winner = std::any_of(winners.begin(), winners.end(), [&](const auto& name) {
						return SameProfileName(profile, name);
					});
					if ((filter == 1 && !winner) || (filter == 2 && winner)) {
						continue;
					}
					const auto label = ProfileDisplayName(profile);
					if (ImGuiMCP::Selectable(label.c_str(), profile == a_active.name, 0, ImGuiMCP::ImVec2{ 0.0F, 0.0F }) &&
						(!SameProfileName(profile, a_active.name) || !a_active.active)) {
						QueueCommand({ CommandType::kLoadProfile, -1, {}, {}, profile });
					}
				}
				ImGuiMCP::EndListBox();
			}
			ImGuiMCP::BeginDisabled(a_active.name.empty());
			if (ImGuiMCP::Button("Delete") && !a_active.name.empty()) {
				QueueCommand({ CommandType::kDeleteProfile, -1, {}, {}, a_active.name });
			}
			ImGuiMCP::EndDisabled();
			ImGuiMCP::SameLine();
			ImGuiMCP::BeginDisabled(a_active.name.empty());
			if (ImGuiMCP::Button("Save")) {
				if (ValidSettings(g_uiSettings)) {
					QueueCommand({ CommandType::kSaveProfile, -1, {}, g_uiSettings, a_active.name, a_active.name, a_active.generation });
				} else {
					SetStatus("Invalid settings; profile was not saved.");
				}
			}
			ImGuiMCP::EndDisabled();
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
			if (a_active.name.empty()) {
				ImGuiMCP::TextWrapped("No profile selected; changes are temporary.");
			} else {
				ImGuiMCP::TextWrapped("Changes are not saved automatically. Save before switching profiles.");
			}
			if (!a_active.active) {
				ImGuiMCP::TextWrapped("Editing only; this profile is not active.");
			}
			ImGuiMCP::TextWrapped("Selecting an active profile activates it; inactive profiles open for editing only.");
			bool changed = RenderWeaponRules(a_active);
			ImGuiMCP::Separator();
			ImGuiMCP::BeginDisabled(a_active.name.empty());
			changed |= ImGuiMCP::Checkbox("Power armor only", &g_uiSettings.powerArmorOnly);
			changed |= ImGuiMCP::InputInt("Layer", &g_uiSettings.layer);
			changed |= ImGuiMCP::InputInt("Priority", &g_uiSettings.priority);
			ImGuiMCP::EndDisabled();
			ImGuiMCP::TextWrapped("Highest priority wins each layer. Save changes to update cycling.");
			ImGuiMCP::Separator();
			return changed;
		}

		void __stdcall RenderSettings()
		{
			const auto active = SyncUiSettings();
			ImGuiMCP::ImVec2 available;
			ImGuiMCP::GetContentRegionAvail(&available);
			bool changed = false;
			if (ImGuiMCP::BeginChild("##ProfilesPanel", ImGuiMCP::ImVec2{ available.x * 0.5F, 0.0F }, 0, 0)) {
				changed = RenderProfiles(active);
			}
			ImGuiMCP::EndChild();
			ImGuiMCP::SameLine();
			const bool showSettings = ImGuiMCP::BeginChild("##SettingsPanel", ImGuiMCP::ImVec2{ 0.0F, 0.0F }, 0, 0);
			if (showSettings) {
				changed |= ImGuiMCP::Checkbox("Static optics", &g_uiSettings.staticOptics);
				changed |= ImGuiMCP::Checkbox("See Through Scopes", &g_uiSettings.seeThroughScopes);
				changed |= ImGuiMCP::InputFloat("Multiplier step", &g_uiSettings.zoomStep, 0.1F, 1.0F, "%.3f");
				changed |= ImGuiMCP::Checkbox("Remember zoom level", &g_uiSettings.rememberZoomLevel);
				changed |= ImGuiMCP::Checkbox("Absolute zoom limits", &g_uiSettings.absoluteZoomLimits);
				const bool minimumChanged = ImGuiMCP::InputFloat(
					g_uiSettings.absoluteZoomLimits ? "Minimum zoom multiplier" : "Minimum zoom ratio",
					&g_uiSettings.minZoomRatio, 0.1F, 1.0F, kZoomLimitFormat);
				const bool maximumChanged = ImGuiMCP::InputFloat(
					g_uiSettings.absoluteZoomLimits ? "Maximum zoom multiplier" : "Maximum zoom ratio",
					&g_uiSettings.maxZoomRatio, 0.1F, 1.0F, kZoomLimitFormat);
				if (minimumChanged || maximumChanged) {
					NormalizeEditedZoomLimits(g_uiSettings.minZoomRatio, g_uiSettings.maxZoomRatio, minimumChanged);
					changed = true;
				}
				ImGuiMCP::TextWrapped(g_uiSettings.absoluteZoomLimits ?
					"Limits are absolute weapon zoom multipliers." :
					"Zoom ratios are relative to the weapon's original multiplier.");
				ImGuiMCP::Separator();
				changed |= ImGuiMCP::InputFloat("Camera offset X", &g_uiSettings.offsetX, 0.1F, 1.0F, "%.3f");
				changed |= ImGuiMCP::InputFloat("Camera offset Y", &g_uiSettings.offsetY, 0.1F, 1.0F, "%.3f");
				changed |= ImGuiMCP::InputFloat("Camera offset Z", &g_uiSettings.offsetZ, 0.1F, 1.0F, "%.3f");
				ImGuiMCP::TextWrapped("Offsets are added to the weapon's original camera offset while aiming.");
				ImGuiMCP::Separator();
				changed |= ImGuiMCP::InputFloat("Yaw", &g_uiSettings.yaw, 0.1F, 10.0F, "%.1f");
				changed |= ImGuiMCP::InputFloat("Pitch", &g_uiSettings.pitch, 0.1F, 10.0F, "%.1f");
				changed |= ImGuiMCP::InputFloat("Roll", &g_uiSettings.roll, 1.0F, 10.0F, "%.1f");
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
			ImGuiMCP::EndChild();
			if (changed && ValidSettings(g_uiSettings)) {
				QueueCommand({ CommandType::kSettings, -1, {}, g_uiSettings, {}, active.name, active.generation });
			}
		}

		void __stdcall RenderSettingsWindow()
		{
			ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2{ 1100.0F, 1171.875F }, ImGuiMCP::ImGuiCond_FirstUseEver);
			bool open = true;
			if (ImGuiMCP::Begin("Scroll Zoom ReFined Settings##ScrollZoomSettingsV5", &open, 0)) {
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
		g_editProfile = GetActiveProfile();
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
		if (F4SEMenuFramework::Hotkeys::Register(kProfileHotkeyId, DIK::Mouse4, OnProfileHotkey) < 0) {
			logger::error("Failed to register Scroll Zoom ReFined profile hotkey");
		}
		PublishProfiles();
		logger::info("Registered Scroll Zoom ReFined node debugger with F4SE Menu Framework");
		spdlog::default_logger()->flush();
	}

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

	void ProcessPending()
	{
		ProcessPendingCommands();
		ProcessWeaponEvents();
	}

	void UpdateRotation(bool a_active, const AimPose& a_pose)
	{
		UpdateHelperRotation(a_active, a_pose);
	}

	void Reset()
	{
		g_gameSessionActive = false;
		g_weaponRefreshPending = false;
		DetachInventoryEvents();
		g_equippedProfileWeapon.reset();
		{
			std::lock_guard lock{ g_uiMutex };
			g_commands.clear();
		}
		RestoreTest();
		UpdateHelperRotation(false, {});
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
