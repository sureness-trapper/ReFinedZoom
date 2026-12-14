#include "WeaponRulesRuntime.h"
#include "RuntimeAccess.h"

#include <algorithm>
#include <format>

namespace ReFinedZoom
{
	namespace
	{
		std::string g_lastWeaponReadError;

		void ReportWeaponReadError(const std::string& a_message)
		{
			if (a_message != g_lastWeaponReadError) {
				g_lastWeaponReadError = a_message;
				logger::warn("Cannot evaluate weapon rules: {}", a_message);
			}
		}

		std::optional<ProfileForm> PersistentForm(RE::TESForm* a_form)
		{
			if (!a_form || (a_form->GetFormID() >> 24) == 0xFF) {
				return std::nullopt;
			}
			const auto* file = a_form->GetFile(0);
			if (!file || !file->IsActive() || !file->IsFormInMod(a_form->GetFormID())) {
				return std::nullopt;
			}
			ProfileForm result{ std::string(file->GetFilename()),
				a_form->GetFormID() & (file->IsLight() ? 0xFFFU : 0xFFFFFFU) };
			return ValidProfileForm(result) ? std::optional<ProfileForm>{ std::move(result) } : std::nullopt;
		}

		template <class T>
		void AppendForms(std::vector<SearchableProfileForm>& a_result, ProfileFormKind a_kind)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			if (!data) {
				return;
			}
			for (auto* form : data->GetFormArray<T>()) {
				auto id = PersistentForm(form);
				if (!id || form->GetDelete()) {
					continue;
				}
				const auto fullName = RE::TESFullName::GetFullName(*form);
				const char* editorId = form->GetFormEditorID();
				auto label = std::format("{} [{} | {:06X}]{}", fullName, id->plugin, id->localId,
					editorId && *editorId ? std::format(" {}", editorId) : std::string{});
				a_result.push_back({ std::move(*id), std::move(label),
					a_kind == ProfileFormKind::kKeyword && editorId ? std::string{ editorId } : std::string{},
					a_kind });
			}
		}
	}

	std::optional<WeaponForProfile> ReadEquippedProfileWeapon()
	{
		auto* player = RuntimeAccess::GetPlayerCharacter();
		auto* process = player ? player->currentProcess : nullptr;
		auto* high = process ? process->middleHigh : nullptr;
		if (!high) {
			return std::nullopt;
		}
		RE::TESForm* object = nullptr;
		RE::TBO_InstanceData* instanceData = nullptr;
		{
			const RE::BSAutoLock lock{ high->equippedItemsLock };
			if (high->equippedItems.empty()) {
				return std::nullopt;
			}
			object = high->equippedItems[0].item.object;
			instanceData = static_cast<RE::TBO_InstanceData*>(high->equippedItems[0].item.instanceData.get());
		}
		if (!object || !object->Is(RE::ENUM_FORM_ID::kWEAP)) {
			return std::nullopt;
		}
		auto weapon = PersistentForm(object);
		auto* inventory = player->inventoryList;
		if (!weapon || !inventory) {
			ReportWeaponReadError("equipped weapon identity or inventory is unavailable");
			return std::nullopt;
		}
		WeaponForProfile result{ std::move(*weapon), {}, RE::PowerArmor::ActorInPowerArmor(*player) };
		const auto collectKeywords = [&result](const RE::BGSKeywordForm* keywordForm) {
			if (!keywordForm) {
				return;
			}
			keywordForm->ForEachKeyword([&result](RE::BGSKeyword* keyword) {
				if (!keyword) {
					return RE::BSContainer::ForEachResult::kContinue;
				}
				const char* editorId = keyword->GetFormEditorID();
				if (editorId && *editorId) {
					result.keywords.emplace_back(editorId);
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
		};
		// BGSKeywordForm is a base of TESObjectWEAP at offset 0x150, so the cast
		// must go through TESObjectWEAP; a void* cast would skip the adjustment.
		if (const auto* weapon = object->As<RE::TESObjectWEAP>()) {
			collectKeywords(static_cast<const RE::BGSKeywordForm*>(weapon));
		}
		// OMOD keywords are applied to the equipped instance, not stored on the
		// OMOD form; GetKeywordData returns the merged keyword list when present.
		if (instanceData) {
			collectKeywords(instanceData->GetKeywordData());
		}
		std::size_t equippedCount = 0;
		std::vector<std::uint32_t> attachmentIds;
		{
			const RE::BSAutoReadLock lock{ inventory->rwLock };
			for (const auto& item : inventory->data) {
				if (item.object != object) {
					continue;
				}
				for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
					if (!stack->IsEquipped()) {
						continue;
					}
					++equippedCount;
					if (!stack->extra) {
						continue;
					}
					const RE::BSAutoReadLock extraLock{ stack->extra->extraRWLock };
					const auto* extra = static_cast<RE::BGSObjectInstanceExtra*>(
						stack->extra->extraData.GetByType(RE::EXTRA_DATA_TYPE::kObjectInstance));
					if (!extra) {
						continue;
					}
					for (const auto& index : extra->GetIndexData()) {
						if (index.disabled) {
							continue;
						}
						attachmentIds.push_back(index.objectID);
					}
				}
			}
		}
		if (equippedCount != 1) {
			ReportWeaponReadError("could not uniquely identify the equipped inventory stack");
			return std::nullopt;
		}
		for (const auto id : attachmentIds) {
			auto* form = RE::TESForm::GetFormByID(id);
			if (!form || !form->Is(RE::ENUM_FORM_ID::kOMOD)) {
				ReportWeaponReadError(std::format("cannot resolve attachment {:08X}", id));
				return std::nullopt;
			}
			auto attachment = PersistentForm(form);
			if (!attachment) {
				ReportWeaponReadError(std::format("cannot identify attachment {:08X}", id));
				return std::nullopt;
			}
			result.attachments.push_back(std::move(*attachment));
		}
		g_lastWeaponReadError.clear();
		return result;
	}

	std::vector<SearchableProfileForm> ReadProfileFormCatalog()
	{
		std::vector<SearchableProfileForm> result;
		AppendForms<RE::TESObjectWEAP>(result, ProfileFormKind::kWeapon);
		AppendForms<RE::BGSMod::Attachment::Mod>(result, ProfileFormKind::kAttachment);
		AppendForms<RE::BGSKeyword>(result, ProfileFormKind::kKeyword);
		std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.label < b.label; });
		return result;
	}
}
