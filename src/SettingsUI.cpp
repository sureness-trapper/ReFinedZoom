#include "PluginUIInternal.h"
#include "Version.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <format>
#include <span>
#include <unordered_map>

namespace ReFinedZoom::PluginUI::Detail
{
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
	constexpr KeyOption kGamepadOptions[] = {
#define SCROLL_ZOOM_GAMEPAD_OPTION(ident, name, code) \
{ name, code },
		F4SEMF_GAMEPAD_LIST(SCROLL_ZOOM_GAMEPAD_OPTION)
#undef SCROLL_ZOOM_GAMEPAD_OPTION
	};
	constexpr float kSettingsWindowWidth = 1100.0F;
	constexpr float kSettingsWindowHeight = 1171.875F;

	bool RenderWeaponRules()
	{
		static bool requestedCatalog = false;
		if (!requestedCatalog) {
			requestedCatalog = true;
			QueueCommand(Commands::RefreshFormCatalog{});
		}
		std::shared_ptr<const std::vector<SearchableProfileForm>> catalog;
		{
			std::lock_guard lock{ g_uiMutex };
			catalog = g_uiFormCatalog;
		}
		const auto formKey = [](ProfileFormKind a_kind, const ProfileForm& a_form) {
			std::string key;
			key.reserve(a_form.plugin.size() + 16);
			key += static_cast<char>('W' + static_cast<int>(a_kind));
			key += '|';
			for (const char c : a_form.plugin) {
				key += (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
			}
			key += '|';
			key += std::to_string(a_form.localId);
			return key;
		};
		static std::shared_ptr<const std::vector<SearchableProfileForm>> indexedCatalog;
		static std::unordered_map<std::string, std::size_t> catalogIndex;
		if (catalog != indexedCatalog) {
			indexedCatalog = catalog;
			catalogIndex.clear();
			if (catalog) {
				catalogIndex.reserve(catalog->size());
				for (std::size_t i = 0; i < catalog->size(); ++i) {
					const auto& entry = (*catalog)[i];
					catalogIndex.try_emplace(formKey(entry.kind, entry.form), i);
				}
			}
		}
		const auto formLabel = [&](const ProfileForm& form, ProfileFormKind kind) {
			if (catalog) {
				const auto found = catalogIndex.find(formKey(kind, form));
				if (found != catalogIndex.end()) {
					return (*catalog)[found->second].label;
				}
			}
			return std::format("{} | {:06X}", form.plugin, form.localId);
		};
		bool changed = false;
		auto& rules = g_uiSettings.weaponRules;
		static int pickerRule = -1;
		static char pickerSearch[128]{};
		static int pickerKind = 0;
		static std::size_t pickerSelected = 0;
		static std::shared_ptr<const std::vector<SearchableProfileForm>> pickerCatalog;
		static std::string pickerLastSearch;
		static int pickerLastKind = -1;
		static std::vector<std::size_t> pickerResults;

		ImGuiMCP::Separator();
		ImGuiMCP::Text("Weapon rules");
		ImGuiMCP::TextWrapped("A profile without rules matches every weapon. A rule requires all listed attachments and keywords; a rule with no weapon set matches any weapon.");
		if (rules.empty()) {
			ImGuiMCP::TextDisabled("No rules yet; add one below.");
		}
		for (std::size_t i = 0; i < rules.size(); ++i) {
			auto& rule = rules[i];
			const bool hasWeapon = !rule.weapon.plugin.empty();
			const std::string weaponLabel = hasWeapon ?
				formLabel(rule.weapon, ProfileFormKind::kWeapon) : std::string{ "Any weapon" };
			std::string attachmentSummary;
			for (const auto& attachment : rule.attachments) {
				if (!attachmentSummary.empty()) {
					attachmentSummary += ", ";
				}
				attachmentSummary += formLabel(attachment, ProfileFormKind::kAttachment);
			}
			const std::string keywordSummary = rule.keywords.empty() ?
				std::string{} : std::format(" | keywords: {}", [&] {
					std::string joined;
					for (const auto& keyword : rule.keywords) {
						if (!joined.empty()) {
							joined += ", ";
						}
						joined += keyword;
					}
					return joined;
				}());
			const auto summary = std::format("{} | requires: {}{}", weaponLabel,
				rule.attachments.empty() ? std::string{ "none" } : attachmentSummary, keywordSummary);
			ImGuiMCP::PushID(static_cast<int>(i));
			const bool open = ImGuiMCP::TreeNodeEx(summary.c_str(),
				ImGuiMCP::ImGuiTreeNodeFlags_Framed | ImGuiMCP::ImGuiTreeNodeFlags_SpanAvailWidth |
				ImGuiMCP::ImGuiTreeNodeFlags_FramePadding);
			// Right-click the card header to remove it; a SameLine button on the
			// framed node row is not clickable in this framework.
			ImGuiMCP::OpenPopupOnItemClick("##RuleContextMenu");
			if (ImGuiMCP::BeginPopup("##RuleContextMenu")) {
				if (ImGuiMCP::MenuItem("Add weapon/attachment/keyword...")) {
					pickerRule = static_cast<int>(i);
					pickerSearch[0] = '\0';
					ImGuiMCP::OpenPopup("##RulePicker");
					ImGuiMCP::EndPopup();
					ImGuiMCP::PopID();
					break;
				}
				if (ImGuiMCP::MenuItem("Remove rule")) {
					rules.erase(rules.begin() + static_cast<long>(i));
					ImGuiMCP::EndPopup();
					ImGuiMCP::PopID();
					changed = true;
					break;
				}
				if (hasWeapon && ImGuiMCP::MenuItem("Remove weapon")) {
					rule.weapon = ProfileForm{};
					ImGuiMCP::EndPopup();
					ImGuiMCP::PopID();
					changed = true;
					break;
				}
				ImGuiMCP::EndPopup();
			}
			if (ImGuiMCP::IsItemHovered()) {
				ImGuiMCP::BeginTooltip();
				ImGuiMCP::PushTextWrapPos(420.0F);
				ImGuiMCP::TextWrapped(hasWeapon ? "Weapon: %s" : "Matches any weapon", weaponLabel.c_str());
				if (rule.attachments.empty()) {
					ImGuiMCP::BulletText("No required attachments");
				} else {
					for (const auto& attachment : rule.attachments) {
						ImGuiMCP::TextWrapped("Requires: %s", formLabel(attachment, ProfileFormKind::kAttachment).c_str());
					}
				}
				if (rule.keywords.empty()) {
					ImGuiMCP::BulletText("No required keywords");
				} else {
					for (const auto& keyword : rule.keywords) {
						ImGuiMCP::TextWrapped("Requires keyword: %s", keyword.c_str());
					}
				}
				ImGuiMCP::PopTextWrapPos();
				ImGuiMCP::EndTooltip();
			}
			if (open) {
				ImGuiMCP::TextDisabled("Required attachments");
				for (std::size_t j = 0; j < rule.attachments.size(); ++j) {
					ImGuiMCP::PushID(static_cast<int>(j));
					// BulletText ignores the wrap position in this framework, so
					// long labels are truncated and shown in full via the tooltip.
					const auto attachmentLabel = formLabel(rule.attachments[j], ProfileFormKind::kAttachment);
					ImGuiMCP::BulletText("%s", attachmentLabel.c_str());
					if (ImGuiMCP::IsItemHovered()) {
						ImGuiMCP::BeginTooltip();
						ImGuiMCP::PushTextWrapPos(420.0F);
						ImGuiMCP::TextWrapped("%s", attachmentLabel.c_str());
						ImGuiMCP::PopTextWrapPos();
						ImGuiMCP::EndTooltip();
					}
					if (ImGuiMCP::SmallButton("Remove")) {
						rule.attachments.erase(rule.attachments.begin() + static_cast<long>(j));
						changed = true;
						break;
					}
					ImGuiMCP::PopID();
				}
				ImGuiMCP::TextDisabled("Required keywords");
				for (std::size_t j = 0; j < rule.keywords.size(); ++j) {
					ImGuiMCP::PushID(static_cast<int>(1000 + static_cast<int>(j)));
					ImGuiMCP::BulletText("%s", rule.keywords[j].c_str());
					if (ImGuiMCP::IsItemHovered()) {
						ImGuiMCP::BeginTooltip();
						ImGuiMCP::PushTextWrapPos(420.0F);
						ImGuiMCP::TextWrapped("%s", rule.keywords[j].c_str());
						ImGuiMCP::PopTextWrapPos();
						ImGuiMCP::EndTooltip();
					}
					if (ImGuiMCP::SmallButton("Remove")) {
						rule.keywords.erase(rule.keywords.begin() + static_cast<long>(j));
						changed = true;
						break;
					}
					ImGuiMCP::PopID();
				}
				ImGuiMCP::TreePop();
			}
			ImGuiMCP::PopID();
		}

		ImGuiMCP::SeparatorText("Add a rule");
		if (ImGuiMCP::Button("Add empty rule")) {
			rules.push_back({});
			changed = true;
		}
		ImGuiMCP::SameLine();
		ImGuiMCP::TextWrapped("Right-click a rule card to add a weapon, attachments or keywords, or to remove them.");
		const auto containsInsensitive = [](const std::string& value, const std::string& needle) {
			return std::search(value.begin(), value.end(), needle.begin(), needle.end(), [](unsigned char a, unsigned char b) {
				return std::tolower(a) == std::tolower(b);
			}) != value.end();
		};

		// Rule picker popup, opened from a rule card's context menu.
		if (pickerRule >= 0 && pickerRule >= static_cast<int>(rules.size())) {
			pickerRule = -1;
		}
		if (pickerRule >= 0) {
			ImGuiMCP::OpenPopup("##RulePicker");
		}
		if (ImGuiMCP::BeginPopupModal("##RulePicker", nullptr, 0)) {
			if (pickerRule < 0 || pickerRule >= static_cast<int>(rules.size())) {
				ImGuiMCP::CloseCurrentPopup();
			} else {
				ImGuiMCP::SetNextWindowSize(ImGuiMCP::ImVec2{ 520.0F, 420.0F },
					ImGuiMCP::ImGuiCond_FirstUseEver);
				ImGuiMCP::Text("Add to rule: %s",
					rules[pickerRule].weapon.plugin.empty() ? "Any weapon" :
					formLabel(rules[pickerRule].weapon, ProfileFormKind::kWeapon).c_str());
				const char* pickerKinds[] = { "Weapons", "Attachments", "Keywords" };
				ImGuiMCP::SetNextItemWidth(175.0F);
				if (ImGuiMCP::BeginCombo("Search type##PickerKind", pickerKinds[pickerKind], 0)) {
					for (int k = 0; k < 3; ++k) {
						if (ImGuiMCP::Selectable(pickerKinds[k], k == pickerKind)) {
							pickerKind = k;
						}
					}
					ImGuiMCP::EndCombo();
				}
				ImGuiMCP::InputText("Search##PickerSearch", pickerSearch, sizeof(pickerSearch), 0, nullptr, nullptr);
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Refresh records")) {
					QueueCommand(Commands::RefreshFormCatalog{});
				}
				ImGuiMCP::TextDisabled("Enter at least two characters. Showing up to 100 matches.");
				const std::string pickerQuery{ pickerSearch };
				if (catalog != pickerCatalog || pickerQuery != pickerLastSearch || pickerKind != pickerLastKind) {
					pickerCatalog = catalog;
					pickerLastSearch = pickerQuery;
					pickerLastKind = pickerKind;
					pickerResults.clear();
					pickerSelected = 0;
					static const ProfileFormKind pickerSearchKinds[] = {
						ProfileFormKind::kWeapon, ProfileFormKind::kAttachment, ProfileFormKind::kKeyword
					};
					if (catalog && pickerQuery.size() >= 2) {
						for (std::size_t c = 0; c < catalog->size() && pickerResults.size() < 100; ++c) {
							const auto& entry = (*catalog)[c];
							if (entry.kind == pickerSearchKinds[pickerKind] && containsInsensitive(entry.label, pickerQuery)) {
								pickerResults.push_back(c);
							}
						}
					}
				}
				ImGuiMCP::BeginDisabled(pickerQuery.size() < 2 || !catalog);
				// Fixed-height list so the buttons below always stay in view;
				// the list scrolls when the window is made smaller.
				if (ImGuiMCP::BeginChild("##PickerResults", ImGuiMCP::ImVec2{ -1.0F, 260.0F }, true)) {
					if (pickerSelected >= pickerResults.size()) {
						pickerSelected = 0;
					}
					for (std::size_t s = 0; s < pickerResults.size(); ++s) {
						const auto c = pickerResults[s];
						const auto& entry = (*catalog)[c];
						ImGuiMCP::PushID(static_cast<int>(c));
						if (ImGuiMCP::Selectable(entry.label.c_str(), s == pickerSelected)) {
							pickerSelected = s;
						}
						ImGuiMCP::PopID();
					}
					if (pickerResults.empty()) {
						ImGuiMCP::TextDisabled("No matches.");
					}
				}
				ImGuiMCP::EndChild();
				ImGuiMCP::EndDisabled();
				ImGuiMCP::BeginDisabled(pickerQuery.size() < 2 || !catalog ||
					pickerSelected >= pickerResults.size());
				if (ImGuiMCP::Button("Add selected")) {
					auto& rule = rules[pickerRule];
					const auto c = pickerResults[pickerSelected];
					const auto& entry = (*catalog)[c];
					if (pickerKind == 0) {
						rule.weapon = entry.form;
					} else if (pickerKind == 1) {
						if (std::none_of(rule.attachments.begin(), rule.attachments.end(), [&](const auto& attachment) {
								return SameProfileForm(attachment, entry.form);
							})) {
							rule.attachments.push_back(entry.form);
						}
					} else if (!entry.editorId.empty() &&
						std::find(rule.keywords.begin(), rule.keywords.end(), entry.editorId) == rule.keywords.end()) {
						rule.keywords.push_back(entry.editorId);
					}
					changed = true;
					pickerRule = -1;
					ImGuiMCP::CloseCurrentPopup();
				}
				ImGuiMCP::EndDisabled();
				ImGuiMCP::SameLine();
				if (ImGuiMCP::Button("Close")) {
					pickerRule = -1;
					ImGuiMCP::CloseCurrentPopup();
				}
			}
			ImGuiMCP::EndPopup();
		}
		return changed;
	}

	bool RenderProfiles(const UiProfile& a_active)
	{
		static char nameBuffer[65]{};
		static std::string suggestedName;
		static std::string lastActiveName;
		static int filter = 0;
		static bool createForWeapon = true;
		static bool weaponHasZoomData = false;

		std::vector<std::string> profiles;
		std::vector<std::string> winners;
		bool weaponAvailable;
		{
			std::lock_guard lock{ g_uiMutex };
			profiles = g_uiProfiles;
			winners = g_uiWinners;
			weaponAvailable = g_uiWeaponAvailable;
		}

		// Evaluate eligibility when the UI opens: checked when a weapon with
		// zoom data is equipped, otherwise greyed out and unchecked. ImGui's
		// IsWindowAppearing() is true on the first frame after the window is
		// (re)created, which is exactly the frame we want.
		if (ImGuiMCP::IsWindowAppearing()) {
			{
				std::lock_guard lock{ g_uiMutex };
				weaponHasZoomData = g_uiWeaponHasZoomData;
			}
			createForWeapon = weaponHasZoomData;
		}

		const auto nextName = NextProfileNameFor(a_active.name, profiles);
		if (suggestedName.empty() || a_active.name != lastActiveName ||
			(nameBuffer == suggestedName && nextName != suggestedName)) {
			std::snprintf(nameBuffer, sizeof(nameBuffer), "%s", nextName.c_str());
			suggestedName = nextName;
			lastActiveName = a_active.name;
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
					QueueCommand(Commands::LoadProfile{ profile });
				}
			}
			ImGuiMCP::EndListBox();
		}
		ImGuiMCP::BeginDisabled(a_active.name.empty());
		if (ImGuiMCP::Button("Delete") && !a_active.name.empty()) {
			QueueCommand(Commands::DeleteProfile{ a_active.name });
		}
		ImGuiMCP::EndDisabled();
		ImGuiMCP::SameLine();
		ImGuiMCP::BeginDisabled(a_active.name.empty());
		if (ImGuiMCP::Button("Save")) {
			if (ValidSettings(g_uiSettings)) {
				QueueCommand(Commands::SaveProfile{ g_uiSettings, a_active.name, a_active.name, a_active.generation });
			} else {
				SetStatus("Invalid settings; profile was not saved.");
			}
		}
		ImGuiMCP::EndDisabled();
		ImGuiMCP::SameLine();
		if (ImGuiMCP::Button("Save as")) {
			if (!a_active.name.empty()) {
				if (ValidSettings(g_uiSettings)) {
					QueueCommand(Commands::DuplicateProfile{ g_uiSettings, nameBuffer, a_active.name, a_active.generation });
				} else {
					SetStatus("Invalid settings; profile was not saved.");
				}
			} else if (ValidSettings(g_uiSettings)) {
				// No profile selected: fall back to a plain create.
				QueueCommand(Commands::CreateProfile{ nameBuffer });
			} else {
				SetStatus("Invalid settings; profile was not saved.");
			}
		}
		if (ImGuiMCP::IsItemHovered()) {
			ImGuiMCP::BeginTooltip();
			ImGuiMCP::PushTextWrapPos(420.0F);
			ImGuiMCP::TextWrapped("Saves the current settings as a new profile named below.");
			ImGuiMCP::PopTextWrapPos();
			ImGuiMCP::EndTooltip();
		}
		ImGuiMCP::InputText("Name##ProfileName", nameBuffer, sizeof(nameBuffer), 0, nullptr, nullptr);
		ImGuiMCP::BeginDisabled(!weaponHasZoomData);
		ImGuiMCP::Checkbox("For current weapon##CreateForWeapon", &createForWeapon);
		ImGuiMCP::EndDisabled();
		ImGuiMCP::SameLine();
		if (ImGuiMCP::Button("Create new profile")) {
			if (createForWeapon && weaponHasZoomData) {
				QueueCommand(Commands::CreateWeaponProfile{ nameBuffer });
			} else {
				QueueCommand(Commands::CreateProfile{ nameBuffer });
			}
		}
		if (ImGuiMCP::IsItemHovered()) {
			ImGuiMCP::BeginTooltip();
			ImGuiMCP::PushTextWrapPos(420.0F);
			ImGuiMCP::TextWrapped(createForWeapon && weaponHasZoomData ?
				"Creates a profile for the equipped weapon: weapon rule, absolute offsets from the weapon's camera offset, and activates it once, ignoring layer and priority." :
				"Creates an empty profile.");
			ImGuiMCP::PopTextWrapPos();
			ImGuiMCP::EndTooltip();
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
		bool changed = RenderWeaponRules();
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
		bool weaponHasZoomData;
		{
			std::lock_guard lock{ g_uiMutex };
			weaponHasZoomData = g_uiWeaponHasZoomData;
		}
		bool changed = false;
		// A two-column table is used instead of child windows because the menu
		// framework's host window reports content sizes that break side-by-side
		// children; tables lay out within the current clip rect reliably.
		if (ImGuiMCP::BeginTable(
				"##SettingsColumns", 2,
				ImGuiMCP::ImGuiTableFlags_Resizable | ImGuiMCP::ImGuiTableFlags_NoBordersInBody)) {
			ImGuiMCP::TableSetupColumn("Profiles", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch);
			ImGuiMCP::TableSetupColumn("Settings", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch);
			ImGuiMCP::TableNextRow();

			ImGuiMCP::TableNextColumn();
			changed = RenderProfiles(active);

			ImGuiMCP::TableNextColumn();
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
			changed |= ImGuiMCP::Checkbox("Absolute offset", &g_uiSettings.absoluteOffset);
			if (ImGuiMCP::IsItemHovered()) {
				ImGuiMCP::BeginTooltip();
				ImGuiMCP::PushTextWrapPos(420.0F);
				ImGuiMCP::TextWrapped(g_uiSettings.absoluteOffset ?
					"Offsets replace the weapon's camera offset while aiming, placing the camera at an absolute position in the weapon's camera space." :
					"Offsets are added to the weapon's own camera offset while aiming.");
				ImGuiMCP::PopTextWrapPos();
				ImGuiMCP::EndTooltip();
			}
			changed |= ImGuiMCP::InputFloat("Camera offset X", &g_uiSettings.offsetX, 0.1F, 1.0F, "%.3f");
			changed |= ImGuiMCP::InputFloat("Camera offset Y", &g_uiSettings.offsetY, 0.1F, 1.0F, "%.3f");
			changed |= ImGuiMCP::InputFloat("Camera offset Z", &g_uiSettings.offsetZ, 0.1F, 1.0F, "%.3f");
			if (ImGuiMCP::Button("Use weapon's camera offset")) {
				QueueCommand(Commands::FillCameraOffset{});
			}
			if (ImGuiMCP::IsItemHovered()) {
				ImGuiMCP::BeginTooltip();
				ImGuiMCP::PushTextWrapPos(420.0F);
				ImGuiMCP::TextWrapped("Fill the offset fields with the equipped weapon's own camera offset from its zoom data. Most useful with absolute offset enabled.");
				ImGuiMCP::PopTextWrapPos();
				ImGuiMCP::EndTooltip();
			}
			ImGuiMCP::TextWrapped(g_uiSettings.absoluteOffset ?
				"Offsets are absolute positions in the weapon's sighted camera space." :
				"Offsets are added to the weapon's original camera offset while aiming.");
			if (g_uiSettings.absoluteOffset && weaponHasZoomData &&
				g_uiSettings.offsetX == 0.0F && g_uiSettings.offsetY == 0.0F && g_uiSettings.offsetZ == 0.0F) {
				ImGuiMCP::TextWrapped("Offsets are zero. Use \"Use weapon's camera offset\" to start from this weapon's sighted position.");
			}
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
			if (g_settingsWindow && g_settingsWindow->IsOpen.load()) {
				if (ImGuiMCP::Button("Close")) {
					g_settingsWindow->IsOpen = false;
					ScheduleGameTask();
				}
			}

			ImGuiMCP::EndTable();
		}
		ImGuiMCP::TextDisabled("ReFined Zoom v%s", REFINED_ZOOM_VERSION);
		if (changed && ValidSettings(g_uiSettings)) {
			QueueCommand(Commands::UpdateSettings{ g_uiSettings, active.name, active.generation });
		}
	}

	void __stdcall RenderSettingsWindow()
	{
		ImGuiMCP::SetNextWindowSize(
			ImGuiMCP::ImVec2{ kSettingsWindowWidth, kSettingsWindowHeight },
			ImGuiMCP::ImGuiCond_FirstUseEver);
		bool open = true;
		const bool visible = ImGuiMCP::Begin("ReFined Zoom Settings##RefinedZoomSettings", &open, 0);
		if (visible) {
			RenderSettings();
		}
		ImGuiMCP::End();
		if (!open && g_settingsWindow) {
			g_settingsWindow->IsOpen = false;
		}
		ScheduleGameTask();
	}

	void RenderHotkeyPicker(const char* a_title, const char* a_id, bool a_gamepad, bool a_allowUnbound)
	{
		ImGuiMCP::PushID(a_id);
		ImGuiMCP::Text("%s", a_title);
		const auto currentKey = F4SEMenuFramework::Hotkeys::GetBinding(a_id);
		auto currentMods = F4SEMenuFramework::Hotkeys::GetModifiers(a_id);
		const char* preview = "UNKNOWN";
		const std::span<const KeyOption> options = a_gamepad ?
			std::span<const KeyOption>{ kGamepadOptions } : std::span<const KeyOption>{ kKeyOptions };
		for (const auto& option : options) {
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
			for (const auto& option : options) {
				if (option.code == 0 && !a_allowUnbound) {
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
			PluginUI::CancelZoomRepeats();
			F4SEMenuFramework::Hotkeys::SetBindingWithModifiers(a_id, newKey, currentMods);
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
		bool debugLogging = DebugLoggingEnabled();
		if (ImGuiMCP::Checkbox("Debug logging", &debugLogging) && !SetDebugLogging(debugLogging)) {
			logger::error("Cannot save the debug logging setting");
		}
		static char boneBuffer[128]{};
		static std::string lastBone;
		const std::string currentBone = GetRotationBone();
		if (currentBone != lastBone) {
			std::snprintf(boneBuffer, sizeof(boneBuffer), "%s", currentBone.c_str());
			lastBone = currentBone;
		}
		ImGuiMCP::InputText("Rotation bone##RotationBone", boneBuffer, sizeof(boneBuffer), 0, nullptr, nullptr);
		const bool boneEditCommitted = ImGuiMCP::IsItemDeactivatedAfterEdit();
		if (ImGuiMCP::IsItemHovered()) {
			ImGuiMCP::BeginTooltip();
			ImGuiMCP::PushTextWrapPos(420.0F);
			ImGuiMCP::TextWrapped(
				"Skeleton bone the viewmodel rotation helper is inserted above. Saved to refined_zoom.json.");
			ImGuiMCP::PopTextWrapPos();
			ImGuiMCP::EndTooltip();
		}
		if (boneEditCommitted) {
			const std::string editedBone = boneBuffer;
			if (editedBone != currentBone) {
				if (SetRotationBone(editedBone)) {
					lastBone = editedBone;
				} else {
					logger::error("Cannot save the rotation bone setting");
					std::snprintf(boneBuffer, sizeof(boneBuffer), "%s", currentBone.c_str());
				}
			}
		}
		ImGuiMCP::Separator();
		if (!GetProcAddress(menuFramework, "SetHotkeyBindingWithModifiers") ||
			!GetProcAddress(menuFramework, "GetHotkeyModifiers")) {
			ImGuiMCP::TextWrapped("A newer F4SE Menu Framework build is required to change these bindings.");
			return;
		}
		ImGuiMCP::TextWrapped("Bindings may also trigger the game's assigned actions, including mouse buttons.");
		ImGuiMCP::TextWrapped("Ctrl, Shift and Alt are keyboard modifiers, including for controller bindings.");
		RenderHotkeyPicker("Open settings - keyboard/mouse", kSettingsHotkeyId, false, false);
		RenderHotkeyPicker("Open settings - controller", kSettingsGamepadHotkeyId, true, true);
		ImGuiMCP::Separator();
		RenderHotkeyPicker("Next profile - keyboard/mouse", kProfileHotkeyId, false, false);
		RenderHotkeyPicker("Next profile - controller", kProfileGamepadHotkeyId, true, false);
		ImGuiMCP::Separator();
		RenderHotkeyPicker("Zoom in - keyboard/mouse", kZoomInHotkeyId, false, true);
		RenderHotkeyPicker("Zoom in - controller", kZoomInGamepadHotkeyId, true, false);
		ImGuiMCP::Separator();
		RenderHotkeyPicker("Zoom out - keyboard/mouse", kZoomOutHotkeyId, false, true);
		RenderHotkeyPicker("Zoom out - controller", kZoomOutGamepadHotkeyId, true, false);
		ImGuiMCP::TextWrapped("Bindings with defaults cannot be unbound.");
		ImGuiMCP::TextWrapped("Bindings are saved by F4SE Menu Framework.");
	}

}
