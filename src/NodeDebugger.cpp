#include "PluginUIInternal.h"

#include <algorithm>
#include <iterator>

#include "RuntimeAccess.h"

namespace ReFinedZoom::PluginUI::Detail
{
	constexpr std::size_t kMaxNodes = 512;
	constexpr std::uint32_t kMaxTreeDepth = 32;

	struct NodeEntry
	{
		RE::NiPointer<RE::NiAVObject> object;
		std::string name;
		std::string path;
		std::uint32_t depth{ 0 };
	};

	std::vector<NodeEntry> g_nodes;
	std::int32_t g_selectedNode{ -1 };
	RE::NiPointer<RE::NiAVObject> g_testNode;
	RE::NiMatrix3 g_testBaseline;
	RE::NiMatrix3 g_testLastWritten;
	bool g_testActive{ false };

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

	bool IsTestingHelper(RE::NiAVObject* a_root)
	{
		static const RE::BSFixedString helperName{ kChestHelperName };
		return g_testActive && g_testNode && a_root->GetObjectByName(helperName) == g_testNode.get();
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

	void ApplyToChestHelper(const RotationAngles& a_angles)
	{
		// Capture the scanner selection before ScanNodes() resets it. The selected
		// node becomes the rotation bone and is persisted to the global config; when
		// nothing usable is selected, the configured bone is used instead.
		RE::NiAVObject* selectedTarget = nullptr;
		std::string selectedName;
		if (g_selectedNode >= 0 && static_cast<std::size_t>(g_selectedNode) < g_nodes.size()) {
			selectedTarget = g_nodes[g_selectedNode].object.get();
			selectedName = g_nodes[g_selectedNode].name;
		}

		ScanNodes();

		auto* player = RuntimeAccess::GetPlayerCharacter();
		auto* root = player ? player->Get3D(true) : nullptr;
		if (!root) {
			SetStatus("Cannot find rotation bone: Get3D(true) returned no root.");
			return;
		}

		RE::NiAVObject* target = nullptr;
		std::string boneName;
		if (selectedTarget && !selectedName.empty() && selectedName != "<unnamed>" &&
			selectedName != kChestHelperName) {
			target = selectedTarget;
			boneName = selectedName;
		} else {
			boneName = GetRotationBone();
		}
		const RE::BSFixedString targetName{ boneName };
		if (!target) {
			target = root->GetObjectByName(targetName);
		}
		if (!target) {
			SetStatus("GetObjectByName could not find '" + boneName + "' in Get3D(true).");
			logger::warn("Chest helper: '{}' was not found under Get3D(true)", boneName);
			spdlog::default_logger()->flush();
			return;
		}

		auto* helper = GetOrInsertChestHelper(root, target, targetName);
		if (!helper) {
			SetStatus("Could not insert or resolve the rotation helper.");
			return;
		}

		// Persist the bone the helper was inserted above (the debug UI's json write).
		if (!SetRotationBone(boneName)) {
			logger::warn("Could not persist rotation bone '{}'", boneName);
		}

		ScanNodes();
		auto entry = std::find_if(g_nodes.begin(), g_nodes.end(), [helper](const NodeEntry& a_node) {
			return a_node.object.get() == helper;
		});
		if (entry == g_nodes.end()) {
			std::string path;
			std::uint32_t depth = 0;
			if (!BuildNodePath(root, helper, path, depth)) {
				SetStatus("The rotation helper was created but its path could not be resolved.");
				return;
			}
			g_nodes.push_back({ RE::NiPointer<RE::NiAVObject>{ helper }, kChestHelperName, path, depth });
			entry = std::prev(g_nodes.end());
		}

		const auto nodeIndex = static_cast<std::int32_t>(std::distance(g_nodes.begin(), entry));
		SelectNode(nodeIndex);
		ApplyTest(a_angles);
		logger::info(
			"Selected rotation helper '{}' above '{}' (0x{:X})",
			entry->path,
			boneName,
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
		SuspendRotationForTest(selected);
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

	void ResetNodes()
	{
		g_nodes.clear();
		g_selectedNode = -1;
		PublishNodes();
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
			QueueCommand(Commands::Scan{});
		}
		ImGuiMCP::SameLine();
		if (ImGuiMCP::Button("Restore")) {
			QueueCommand(Commands::Restore{});
		}
		ImGuiMCP::SameLine();
		ImGuiMCP::Text("%s", testActive ? "Test rotation active" : "No test rotation");

		ImGuiMCP::Separator();
		const RotationAngles angles = AimPoseAngles(
			AimPose{ 0.0F, 0.0F, 0.0F, g_uiSettings.pitch, g_uiSettings.yaw, g_uiSettings.roll });
		ImGuiMCP::Text("Uses the angles from Settings.");
		if (ImGuiMCP::Button("Apply To Selected")) {
			QueueCommand(Commands::Apply{ angles });
		}
		ImGuiMCP::SameLine();
		if (ImGuiMCP::Button("Insert Chest Helper + Apply")) {
			QueueCommand(Commands::InsertHelper{ angles });
		}

		ImGuiMCP::Separator();
		ImGuiMCP::TextWrapped("%s", status.empty() ? "Press Scan to read the first-person scene." : status.c_str());
		ImGuiMCP::Separator();

		if (ImGuiMCP::BeginChild("##RefinedZoomNodes", ImGuiMCP::ImVec2{ 0.0F, 0.0F }, ImGuiMCP::ImGuiChildFlags_Border, 0)) {
			for (std::size_t index = 0; index < nodes.size(); ++index) {
				const auto& node = nodes[index];
				const std::string label =
					std::string(node.depth * 2, ' ') + node.name + "##" + std::to_string(index);
				if (ImGuiMCP::Selectable(label.c_str(), static_cast<std::int32_t>(index) == selected)) {
					QueueCommand(Commands::Select{ static_cast<std::int32_t>(index) });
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
		ImGuiMCP::Begin("ReFined Zoom Node Debugger##RefinedZoom", &open, 0);
		RenderContent();
		ImGuiMCP::End();
		if (!open && g_window) {
			g_window->IsOpen = false;
		}
	}

}
