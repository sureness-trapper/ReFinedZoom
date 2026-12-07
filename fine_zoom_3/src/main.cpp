#include <atomic>
#include <cstdint>
#include <optional>

namespace
{
	constexpr std::uint32_t kMaxSnapshotsPerProcess = 16;
	std::atomic<std::uint32_t> g_snapshotCount{ 0 };
	std::atomic_bool g_snapshotLimitWarningLogged{ false };
	const F4SE::TaskInterface* g_taskInterface = nullptr;

	std::optional<std::uint32_t> ReserveSnapshot()
	{
		auto count = g_snapshotCount.load(std::memory_order_relaxed);
		while (count < kMaxSnapshotsPerProcess) {
			if (g_snapshotCount.compare_exchange_weak(count, count + 1, std::memory_order_relaxed)) {
				return count + 1;
			}
		}

		if (!g_snapshotLimitWarningLogged.exchange(true, std::memory_order_relaxed)) {
			logger::warn("Read-only snapshot limit reached; restart Fallout 4 to collect more snapshots");
			spdlog::default_logger()->flush();
		}
		return std::nullopt;
	}

	void LogReadOnlySnapshot(std::uint32_t a_snapshotNumber)
	{
		logger::info("FineZoom3 read-only snapshot {} (no game data modified)", a_snapshotNumber);

		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			logger::warn("Snapshot: player singleton is unavailable");
			spdlog::default_logger()->flush();
			return;
		}

		auto* process = player->currentProcess;
		auto* middleHigh = process ? process->middleHigh : nullptr;
		if (!middleHigh || middleHigh->equippedItems.empty()) {
			logger::info("Equipped gun: none");
			spdlog::default_logger()->flush();
			return;
		}

		const auto& equippedItem = middleHigh->equippedItems[0];
		auto* weaponForm = equippedItem.item.object;
		if (!weaponForm || !weaponForm->Is(RE::ENUM_FORM_ID::kWEAP)) {
			logger::warn("Snapshot: first equipped item is not a weapon");
			spdlog::default_logger()->flush();
			return;
		}

		logger::info("Equipped gun: formID=0x{:08X}", weaponForm->GetFormID());
		auto* weaponData = static_cast<RE::TESObjectWEAP::InstanceData*>(equippedItem.item.instanceData.get());
		if (!weaponData) {
			logger::warn("Snapshot: weapon instance data is unavailable");
			spdlog::default_logger()->flush();
			return;
		}

		auto* zoomData = weaponData->zoomData;
		auto* rangedData = weaponData->rangedData;
		if (zoomData) {
			logger::info(
				"Zoom data: formID=0x{:08X}, multiplier={:.4f}, overlay={}, "
				"isModFormID={}, cameraOffset=({:.3f}, {:.3f}, {:.3f})",
				zoomData->GetFormID(),
				zoomData->zoomData.fovMult,
				zoomData->zoomData.overlay,
				zoomData->zoomData.isModFormID,
				zoomData->zoomData.cameraOffset.x,
				zoomData->zoomData.cameraOffset.y,
				zoomData->zoomData.cameraOffset.z);
		} else {
			logger::info("Zoom data: none");
		}

		if (rangedData) {
			logger::info("Sighted transition: {:.4f} seconds", rangedData->sightedTransitionSeconds);
		} else {
			logger::info("Ranged data: none");
		}

		spdlog::default_logger()->flush();
	}

	void F4SEAPI OnF4SEMessage(F4SE::MessagingInterface::Message* a_message)
	{
		if (!a_message ||
			(a_message->type != F4SE::MessagingInterface::kPostLoadGame &&
				a_message->type != F4SE::MessagingInterface::kNewGame)) {
			return;
		}

		if (!g_taskInterface) {
			logger::error("Cannot schedule read-only snapshot: F4SE task interface is unavailable");
			spdlog::default_logger()->flush();
			return;
		}

		g_taskInterface->AddTask([] {
			if (const auto snapshotNumber = ReserveSnapshot()) {
				LogReadOnlySnapshot(*snapshotNumber);
			}
		});
	}
}

extern "C" DLLEXPORT bool F4SEAPI F4SEPlugin_Query(
	const F4SE::QueryInterface* a_f4se,
	F4SE::PluginInfo* a_info)
{
#ifndef NDEBUG
	auto sink = std::make_shared<spdlog::sinks::msvc_sink_mt>();
#else
	auto logDirectory = logger::log_directory();
	if (!logDirectory) {
		return false;
	}

	*logDirectory /= "fine_zoom_3.log";
	auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logDirectory->string(), true);
#endif

	auto log = std::make_shared<spdlog::logger>("fine_zoom_3"s, std::move(sink));
#ifndef NDEBUG
	log->set_level(spdlog::level::trace);
#else
	log->set_level(spdlog::level::info);
	log->flush_on(spdlog::level::warn);
#endif

	spdlog::set_default_logger(std::move(log));
	spdlog::set_pattern("%g(%#): [%^%l%$] %v"s);
	logger::info("fine_zoom_3: F4SE Query");

	a_info->infoVersion = F4SE::PluginInfo::kVersion;
	a_info->name = "fine_zoom_3";
	a_info->version = 1;

	if (a_f4se->IsEditor()) {
		logger::critical("Loaded in Creation Kit; refusing to load");
		return false;
	}

	return true;
}

extern "C" DLLEXPORT bool F4SEAPI F4SEPlugin_Load(const F4SE::LoadInterface* a_f4se)
{
	F4SE::Init(a_f4se);
	g_taskInterface = F4SE::GetTaskInterface();
	const auto* messaging = F4SE::GetMessagingInterface();
	if (!g_taskInterface || !messaging) {
		logger::critical("Failed to register read-only snapshot: an F4SE interface is unavailable");
		return false;
	}
	if (!messaging->RegisterListener(OnF4SEMessage)) {
		logger::critical("Failed to register read-only snapshot listener");
		return false;
	}

	logger::info("fine_zoom_3: F4SE Load succeeded");
	return true;
}
