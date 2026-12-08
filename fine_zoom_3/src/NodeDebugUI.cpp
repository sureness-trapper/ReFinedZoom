#include "NodeDebugUI.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "PrismaUI_F4_API.h"
#include "RE/Bethesda/BSFixedString.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/NetImmerse/NiNode.h"

namespace FineZoom3::NodeDebugUI
{
	namespace
	{
		constexpr std::string_view kViewPath = "FineZoom3/index.html";
		constexpr std::size_t kMaxNodes = 512;
		constexpr std::uint32_t kMaxTreeDepth = 32;
		constexpr float kDegreesToRadians = 0.01745329252F;
		constexpr float kMatrixComparisonTolerance = 0.0005F;
		constexpr std::string_view kTestHelperAction = "test-inertia-helper:";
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

		PRISMA_UI_API::IVPrismaUI10* g_api{ nullptr };
		PrismaView g_view{ 0 };
		bool g_domReady{ false };
		bool g_visible{ false };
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
					result.entry[row].pt[column] =
						a_lhs.entry[row].pt[0] * a_rhs.entry[0].pt[column] +
						a_lhs.entry[row].pt[1] * a_rhs.entry[1].pt[column] +
						a_lhs.entry[row].pt[2] * a_rhs.entry[2].pt[column];
				}
				result.entry[row].v.w = a_lhs.entry[row].v.w;
			}
			return result;
		}

		RE::NiMatrix3 RotationX(float a_angle)
		{
			RE::NiMatrix3 result;
			result.MakeIdentity();
			const float cosine = std::cos(a_angle);
			const float sine = std::sin(a_angle);
			result.entry[1].pt[1] = cosine;
			result.entry[1].pt[2] = -sine;
			result.entry[2].pt[1] = sine;
			result.entry[2].pt[2] = cosine;
			return result;
		}

		RE::NiMatrix3 RotationY(float a_angle)
		{
			RE::NiMatrix3 result;
			result.MakeIdentity();
			const float cosine = std::cos(a_angle);
			const float sine = std::sin(a_angle);
			result.entry[0].pt[0] = cosine;
			result.entry[0].pt[2] = sine;
			result.entry[2].pt[0] = -sine;
			result.entry[2].pt[2] = cosine;
			return result;
		}

		RE::NiMatrix3 RotationZ(float a_angle)
		{
			RE::NiMatrix3 result;
			result.MakeIdentity();
			const float cosine = std::cos(a_angle);
			const float sine = std::sin(a_angle);
			result.entry[0].pt[0] = cosine;
			result.entry[0].pt[1] = -sine;
			result.entry[1].pt[0] = sine;
			result.entry[1].pt[1] = cosine;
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
					if (std::abs(a_lhs.entry[row].pt[column] - a_rhs.entry[row].pt[column]) >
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

			std::size_t childIndex = 0;
			for (auto& child : node->children) {
				if (child && g_nodes.size() < kMaxNodes) {
					CollectNodes(child.get(), path + " [" + std::to_string(childIndex) + "]", a_depth + 1);
				}
				++childIndex;
			}
		}

		void AppendJsonString(std::string& a_output, std::string_view a_value)
		{
			static constexpr char kHex[] = "0123456789abcdef";
			a_output.push_back('"');
			for (const unsigned char character : a_value) {
				switch (character) {
				case '"':
					a_output += "\\\"";
					break;
				case '\\':
					a_output += "\\\\";
					break;
				case '\b':
					a_output += "\\b";
					break;
				case '\f':
					a_output += "\\f";
					break;
				case '\n':
					a_output += "\\n";
					break;
				case '\r':
					a_output += "\\r";
					break;
				case '\t':
					a_output += "\\t";
					break;
				default:
					if (character < 0x20) {
						a_output += "\\u00";
						a_output.push_back(kHex[character >> 4]);
						a_output.push_back(kHex[character & 0x0F]);
					} else {
						a_output.push_back(static_cast<char>(character));
					}
					break;
				}
			}
			a_output.push_back('"');
		}

		std::string SerializeNodes()
		{
			std::string json = "{\"nodes\":[";
			for (std::size_t index = 0; index < g_nodes.size(); ++index) {
				if (index != 0) {
					json.push_back(',');
				}
				const auto& entry = g_nodes[index];
				json += "{\"id\":" + std::to_string(index) + ",\"depth\":" +
					std::to_string(entry.depth) + ",\"name\":";
				AppendJsonString(json, entry.name);
				json += ",\"path\":";
				AppendJsonString(json, entry.path);
				json.push_back('}');
			}
			json += "],\"selected\":" + std::to_string(g_selectedNode) +
				",\"testActive\":" + (g_testActive ? "true" : "false") + "}";
			return json;
		}

		void PublishNodes()
		{
			if (!g_api || !g_domReady || !g_api->IsValid(g_view)) {
				return;
			}
			const auto payload = SerializeNodes();
			g_api->InteropCall(g_view, "setNodes", payload.c_str());
		}

		void SetStatus(const char* a_status)
		{
			if (g_api && g_domReady && g_api->IsValid(g_view)) {
				g_api->InteropCall(g_view, "setStatus", a_status);
			}
		}

		void ScanNodes()
		{
			g_nodes.clear();
			g_selectedNode = -1;

			auto* player = RE::PlayerCharacter::GetSingleton();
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
				std::size_t childIndex = 0;
				bool foundChild = false;
				for (auto& child : parent->children) {
					if (child.get() == chain[i]) {
						foundChild = true;
						break;
					}
					++childIndex;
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

			const auto targetChild = std::find_if(parent->children.begin(), parent->children.end(), [a_target](const auto& a_child) {
				return a_child.get() == a_target;
			});
			if (targetChild == parent->children.end()) {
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

			auto* player = RE::PlayerCharacter::GetSingleton();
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

		bool ParseAngle(std::string_view a_value, float& a_angle)
		{
			if (a_value.empty()) {
				return false;
			}
			const auto [end, error] = std::from_chars(
				a_value.data(), a_value.data() + a_value.size(), a_angle, std::chars_format::general);
			return error == std::errc{} && end == a_value.data() + a_value.size() &&
				std::isfinite(a_angle) && a_angle >= -180.0F && a_angle <= 180.0F;
		}

		bool ParseRotationAngles(std::string_view a_value, RotationAngles& a_angles)
		{
			std::array<float*, 3> angles{ &a_angles.pitch, &a_angles.yaw, &a_angles.roll };
			for (std::size_t i = 0; i < angles.size(); ++i) {
				const auto separator = a_value.find(',');
				if ((i < angles.size() - 1) != (separator != std::string_view::npos)) {
					return false;
				}

				const auto part = a_value.substr(0, separator);
				if (!ParseAngle(part, *angles[i])) {
					return false;
				}
				if (separator != std::string_view::npos) {
					a_value.remove_prefix(separator + 1);
				} else {
					a_value.remove_prefix(a_value.size());
				}
			}
			return a_value.empty();
		}

		bool ParseNodeIndex(std::string_view a_value, std::int32_t& a_index)
		{
			if (a_value.empty()) {
				return false;
			}
			const auto [end, error] = std::from_chars(a_value.data(), a_value.data() + a_value.size(), a_index);
			return error == std::errc{} && end == a_value.data() + a_value.size() &&
				a_index >= 0 && static_cast<std::size_t>(a_index) < g_nodes.size();
		}

		void SelectNode(std::int32_t a_index)
		{
			if (static_cast<std::size_t>(a_index) >= g_nodes.size()) {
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

		void OnNodeAction(const char* a_argument)
		{
			if (!a_argument) {
				SetStatus("Received an empty UI action.");
				return;
			}

			const std::string_view action{ a_argument };
			if (action == "scan") {
				ScanNodes();
			} else if (action.starts_with(kTestHelperAction)) {
				RotationAngles angles;
				if (ParseRotationAngles(action.substr(kTestHelperAction.size()), angles)) {
					TestInertiaHelperBone(angles);
				} else {
					SetStatus("Enter pitch, yaw, and roll from -180 to 180 degrees.");
				}
			} else if (action.starts_with("test:")) {
				RotationAngles angles;
				if (ParseRotationAngles(action.substr(5), angles)) {
					ApplyTest(angles);
				} else {
					SetStatus("Enter pitch, yaw, and roll from -180 to 180 degrees.");
				}
			} else if (action == "restore") {
				RestoreTest();
				SetStatus("Test rotation restored where possible; the helper remains as an identity pass-through.");
				PublishNodes();
			} else if (action == "close") {
				g_visible = false;
				if (g_api && g_api->IsValid(g_view)) {
					g_api->Unfocus(g_view);
					g_api->Hide(g_view);
				}
			} else if (action.starts_with("select:")) {
				std::int32_t index = -1;
				if (ParseNodeIndex(action.substr(7), index)) {
					SelectNode(index);
				} else {
					SetStatus("Invalid node selection. Scan again.");
				}
			}
		}

		void OnDomReady(PrismaView a_view)
		{
			g_domReady = true;
			g_api->BindUIEvent(a_view, "nodeAction", OnNodeAction);
			g_api->InteropCall(a_view, "setStatus", "Connected to FineZoom3.");
			PublishNodes();
		}
	}

	void Initialize()
	{
		g_api = PRISMA_UI_API::RequestPluginAPI<PRISMA_UI_API::IVPrismaUI10>();
		if (!g_api) {
			logger::warn("PrismaUI_F4 is unavailable; in-game node debugger is disabled");
			spdlog::default_logger()->flush();
			return;
		}
		logger::info("PrismaUI_F4 API v10 acquired");
		spdlog::default_logger()->flush();
	}

	void CreateView()
	{
		if (!g_api) {
			return;
		}
		if (g_view && g_api->IsValid(g_view)) {
			return;
		}

		g_domReady = false;
		g_view = g_api->CreateView(kViewPath.data(), OnDomReady);
		if (!g_view) {
			logger::error("PrismaUI_F4 failed to create view '{}'", kViewPath);
			spdlog::default_logger()->flush();
			return;
		}
		g_api->SetViewRole(g_view, PRISMA_UI_API::ViewRole::kPanel);
		g_api->Hide(g_view);
		logger::info("Created PrismaUI node debugger view");
		spdlog::default_logger()->flush();
	}

	void Toggle()
	{
		if (!g_api || !g_view || !g_api->IsValid(g_view)) {
			SetStatus("PrismaUI view is not ready yet.");
			return;
		}

		g_visible = !g_visible;
		if (g_visible) {
			g_api->Show(g_view);
			g_api->Focus(g_view, false);
			ScanNodes();
		} else {
			g_api->Unfocus(g_view);
			g_api->Hide(g_view);
		}
	}

	void Reset()
	{
		RestoreTest();
		g_nodes.clear();
		g_selectedNode = -1;
		g_visible = false;
		if (g_api && g_view && g_api->IsValid(g_view)) {
			g_api->Unfocus(g_view);
			g_api->Hide(g_view);
		}
	}

}
