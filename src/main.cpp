#include "ZoomController.h"
#include "PluginUI.h"
#include "Settings.h"
#include "Version.h"

#include <atomic>

namespace
{
	constexpr std::uint32_t kLegacyRuntime = 0x010A0A30;
	constexpr std::uint32_t kCurrentRuntime = 0x010B0F00;
	constexpr std::uint32_t kMinimumF4SEVersion = 0x00060170;

	struct F4SEPluginVersionData
	{
		std::uint32_t dataVersion;
		std::uint32_t pluginVersion;
		char name[256];
		char author[256];
		std::uint32_t addressIndependence;
		std::uint32_t structureIndependence;
		std::uint32_t compatibleVersions[16];
		std::uint32_t f4seVersionRequired;
		std::uint32_t reservedNonBreaking;
		std::uint32_t reservedBreaking;
		std::uint8_t reserved[512];
	};

	static_assert(sizeof(F4SEPluginVersionData) == 0x45C);
}

extern "C"
{
	DLLEXPORT constinit F4SEPluginVersionData F4SEPlugin_Version{
		1,
		1,
		"ReFined Zoom",
		"sureness-trapper",
		0,
		0,
		{ kLegacyRuntime, kCurrentRuntime },
		kMinimumF4SEVersion
	};
}

namespace
{
	bool g_gameDataReadyTaskQueued{ false };
	std::atomic<std::uint64_t> g_loadGeneration{ 0 };

	void ScheduleGameLoaded(bool a_reloadProfiles)
	{
		const auto* task = F4SE::GetTaskInterface();
		if (!task) {
			logger::error("Cannot initialize weapon rules after loading: F4SE task interface is unavailable");
			return;
		}
		const auto generation = g_loadGeneration.load();
		task->AddTask([generation, a_reloadProfiles] {
			if (generation == g_loadGeneration.load()) {
				ReFinedZoom::PluginUI::GameLoaded(a_reloadProfiles);
			}
		});
	}

	void F4SEAPI OnF4SEMessage(F4SE::MessagingInterface::Message* a_message)
	{
		if (!a_message) {
			return;
		}

		switch (a_message->type) {
		case F4SE::MessagingInterface::kGameDataReady:
			if (!g_gameDataReadyTaskQueued) {
				const auto* task = F4SE::GetTaskInterface();
				if (!task) {
					logger::error("Cannot initialize ReFined Zoom: F4SE task interface is unavailable");
					spdlog::default_logger()->flush();
					break;
				}

				g_gameDataReadyTaskQueued = true;
				task->AddTask([] {
					logger::info("Initializing ReFined Zoom on the game thread");
					ReFinedZoom::InstallInputHandler();
					ReFinedZoom::PluginUI::RegisterWeaponEvents();
					spdlog::default_logger()->flush();
				});
			}
			break;
		case F4SE::MessagingInterface::kPostLoad:
			ReFinedZoom::PluginUI::Register();
			break;
		case F4SE::MessagingInterface::kNewGame:
			++g_loadGeneration;
			ReFinedZoom::ResetZoomState();
			ReFinedZoom::PluginUI::Reset();
			ScheduleGameLoaded(true);
			break;
		case F4SE::MessagingInterface::kPreLoadGame:
			++g_loadGeneration;
			ReFinedZoom::ResetZoomState();
			ReFinedZoom::PluginUI::Reset();
			break;
		case F4SE::MessagingInterface::kPostLoadGame:
			ScheduleGameLoaded(a_message->data != nullptr);
			break;
		default:
			break;
		}
	}
}

extern "C" DLLEXPORT bool F4SEAPI F4SEPlugin_Query(
	const F4SE::QueryInterface* a_f4se,
	F4SE::PluginInfo* a_info)
{
	a_info->infoVersion = F4SE::PluginInfo::kVersion;
	a_info->name = "ReFined Zoom";
	a_info->version = 1;
	logger::info("ReFined Zoom: F4SE Query");

	if (a_f4se->IsEditor()) {
		logger::critical("Loaded in Creation Kit; refusing to load");
		return false;
	}

	if (a_f4se->F4SEVersion() < REL::Version{ 0, 6, 23, 0 }) {
		logger::critical("ReFined Zoom requires F4SE 0.6.23 or newer");
		return false;
	}

	const auto runtime = a_f4se->RuntimeVersion();
	if (runtime != REL::Version{ 1, 10, 163, 0 } &&
		runtime != REL::Version{ 1, 11, 240, 0 }) {
		logger::critical(
			"Unsupported runtime {}; ReFined Zoom supports Fallout 4 1.10.163 and 1.11.240",
			runtime.string());
		return false;
	}

	return true;
}

extern "C" DLLEXPORT bool F4SEAPI F4SEPlugin_Load(const F4SE::LoadInterface* a_f4se)
{
	if (a_f4se->IsEditor() ||
		a_f4se->F4SEVersion() < REL::Version{ 0, 6, 23, 0 } ||
		(a_f4se->RuntimeVersion() != F4SE::RUNTIME_1_10_163 &&
			a_f4se->RuntimeVersion() != F4SE::RUNTIME_1_11_240)) {
		logger::critical("Unsupported Fallout 4 runtime or F4SE version");
		return false;
	}

	F4SE::Init(a_f4se, { .logName = "refined_zoom", .hook = false });
	ReFinedZoom::LoadSettings();
	const auto* messaging = F4SE::GetMessagingInterface();
	if (!messaging) {
		logger::critical("Failed to register plugin messaging listener: F4SE interface is unavailable");
		return false;
	}
	if (!messaging->RegisterListener(OnF4SEMessage)) {
		logger::critical("Failed to register plugin messaging listener");
		return false;
	}

	logger::info("ReFined Zoom v{}: F4SE Load succeeded", REFINED_ZOOM_VERSION);
	return true;
}
