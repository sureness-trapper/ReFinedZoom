#include "NodeDebugUI.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "RuntimeAccess.h"
#include "third_party/F4SEMenuFramework.h"

namespace FineZoom3::NodeDebugUI
{
	namespace
	{
		constexpr std::size_t kMaxNodes = 512;
		constexpr std::uint32_t kMaxTreeDepth = 32;
		constexpr float kDegreesToRadians = 0.01745329252F;
		constexpr float kMatrixComparisonTolerance = 0.0005F;
		constexpr const char* kInertiaTestBoneName = "FineZoom3_ChestTestNode";

		struct RotationAngles
		{
			float pitch{ 10.0F };
			float yaw{ 20.0F };
			float roll{ 30.0F };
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
			kRestore
		};

		struct Command
		{
			CommandType type{ CommandType::kScan };
			std::int32_t index{ -1 };
			RotationAngles angles;
		};

		// The ImGui callback runs on the render thread; it only reads this snapshot and
		// queues commands. All scene-graph access happens on the game thread.
		std::mutex g_uiMutex;
		std::vector<UiNode> g_uiNodes;
		std::int32_t g_uiSelected{ -1 };
		bool g_uiTestActive{ false };
		std::string g_uiStatus;
		std::vector<Command> g_commands;
		RotationAngles g_uiAngles;
		MENU_WINDOW g_window{ nullptr };

		std::vector<NodeEntry> g_nodes;
		std::int32_t g_selectedNode{ -1 };
		RE::NiPointer<RE::NiAVObject> g_testNode;
		RE::NiMatrix3 g_testBaseline;
		RE::NiMatrix3 g_testLastWritten;
		bool g_testActive{ false };
		std::vector<RE::NiPointer<RE::NiNode>> g_helperBones;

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

		RE::NiMatrix3 AddTestRotation(const RE::NiMatrix3& a_rotation, const RotationAngles& a_angles)
		{
			auto result = Multiply(a_rotation, RotationX(a_angles.pitch * kDegreesToRadians));
			result = Multiply(result, RotationY(a_angles.yaw * kDegreesToRadians));
			return Multiply(result, RotationZ(a_angles.roll * kDegreesToRadians));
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

		void SetStatus(const char* a_status)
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

		RE::NiNode* GetOrInsertInertiaTestBone(
			RE::NiAVObject* a_root,
			RE::NiAVObject* a_target,
			const RE::BSFixedString& a_targetName)
		{
			if (!a_root || !a_target) {
				return nullptr;
			}

			static const RE::BSFixedString kHelperBoneName{ kInertiaTestBoneName };
			if (auto* existing = a_root->GetObjectByName(kHelperBoneName)) {
				auto* existingNode = existing->IsNode();
				if (existingNode && existingNode->GetObjectByName(a_targetName) == a_target) {
					return existingNode;
				}
				logger::warn(
					"Inertia helper test: found '{}' but it does not contain the resolved '{}'; refusing to alter the scene tree",
					kInertiaTestBoneName,
					a_targetName.c_str());
				spdlog::default_logger()->flush();
				return nullptr;
			}

			auto* parent = a_target->parent;
			if (!parent) {
				logger::warn("Inertia helper test: target '{}' has no parent node", a_targetName.c_str());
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
				logger::warn("Inertia helper test: target '{}' is missing from its parent node's child list", a_targetName.c_str());
				spdlog::default_logger()->flush();
				return nullptr;
			}

			auto* inserted = new RE::NiNode(1);
			if (!inserted) {
				SetStatus("Could not allocate the Inertia test helper node.");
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
				"Inserted Inertia test helper '{}' above '{}' (0x{:X})",
				kInertiaTestBoneName,
				a_targetName.c_str(),
				reinterpret_cast<std::uintptr_t>(a_target));
			spdlog::default_logger()->flush();
			return inserted;
		}

		void TestInertiaHelperBone(const RotationAngles& a_angles)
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
				logger::warn("Inertia helper test: Chest was not found under Get3D(true)");
				spdlog::default_logger()->flush();
				return;
			}

			auto* helper = GetOrInsertInertiaTestBone(root, chest, kChestNodeName);
			if (!helper) {
				SetStatus("Could not insert or resolve the Inertia test helper above Chest.");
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
					SetStatus("The Inertia helper was created but its path could not be resolved.");
					return;
				}
				g_nodes.push_back({ RE::NiPointer<RE::NiAVObject>{ helper }, kInertiaTestBoneName, path, depth });
				entry = std::prev(g_nodes.end());
			}

			const auto nodeIndex = static_cast<std::int32_t>(std::distance(g_nodes.begin(), entry));
			SelectNode(nodeIndex);
			ApplyTest(a_angles);
			logger::info(
				"Inertia helper test selected '{}' above Chest (0x{:X})",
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
			RestoreTest();
			g_testNode = g_nodes[g_selectedNode].object;
			g_testBaseline = selected->local.rotate;
			g_testLastWritten = AddTestRotation(g_testBaseline, a_angles);
			g_testActive = true;
			selected->local.rotate = g_testLastWritten;
			SetStatus("Applied the entered pitch, yaw, and roll once.");
			PublishNodes();
			logger::info("Testing node '{}' (0x{:X}) with pitch={:.2f}, yaw={:.2f}, roll={:.2f} degrees",
				g_nodes[g_selectedNode].path,
				reinterpret_cast<std::uintptr_t>(selected),
				a_angles.pitch,
				a_angles.yaw,
				a_angles.roll);
			spdlog::default_logger()->flush();
		}

		void ProcessPendingCommands();

		void QueueCommand(const Command& a_command)
		{
			{
				std::lock_guard lock{ g_uiMutex };
				g_commands.push_back(a_command);
			}
			// A blocking window pauses player controls, so don't rely on PerFrameUpdate alone.
			if (const auto* task = F4SE::GetTaskInterface()) {
				task->AddTask([] { ProcessPendingCommands(); });
			}
		}

		bool AnglesInRange(const RotationAngles& a_angles)
		{
			const auto valid = [](float a_value) {
				return std::isfinite(a_value) && a_value >= -180.0F && a_value <= 180.0F;
			};
			return valid(a_angles.pitch) && valid(a_angles.yaw) && valid(a_angles.roll);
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
					TestInertiaHelperBone(a_command.angles);
				} else {
					SetStatus("Enter pitch, yaw, and roll from -180 to 180 degrees.");
				}
				break;
			case CommandType::kRestore:
				RestoreTest();
				SetStatus("Test rotation restored where possible; the helper remains as an identity pass-through.");
				PublishNodes();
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
			ImGuiMCP::InputFloat("Pitch", &g_uiAngles.pitch, 1.0F, 10.0F, "%.1f");
			ImGuiMCP::InputFloat("Yaw", &g_uiAngles.yaw, 1.0F, 10.0F, "%.1f");
			ImGuiMCP::InputFloat("Roll", &g_uiAngles.roll, 1.0F, 10.0F, "%.1f");
			if (ImGuiMCP::Button("Apply To Selected")) {
				QueueCommand({ CommandType::kApply, -1, g_uiAngles });
			}
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Insert Chest Helper + Apply")) {
				QueueCommand({ CommandType::kInsertHelper, -1, g_uiAngles });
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
			if (!g_window) {
				return;
			}
			const bool open = !g_window->IsOpen.load();
			g_window->IsOpen = open;
			if (open) {
				QueueCommand({ CommandType::kScan });
			}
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
		F4SEMenuFramework::AddSectionItem("Node Debugger", RenderContent);
		g_window = F4SEMenuFramework::AddWindow(RenderWindow, true);
		F4SEMenuFramework::Hotkeys::Register("ScrollZoomReFined.NodeDebugger", DIK::F6, OnHotkey);
		logger::info("Registered Scroll Zoom ReFined node debugger with F4SE Menu Framework");
		spdlog::default_logger()->flush();
	}

	void ProcessPending()
	{
		ProcessPendingCommands();
	}

	void Reset()
	{
		{
			std::lock_guard lock{ g_uiMutex };
			g_commands.clear();
		}
		RestoreTest();
		g_nodes.clear();
		g_selectedNode = -1;
		PublishNodes();
		SetStatus("Scene reset. Press Scan after loading.");
		if (g_window) {
			g_window->IsOpen = false;
		}
	}

}
