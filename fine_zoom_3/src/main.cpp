#include "ZoomController.h"
#include "NodeDebugUI.h"

namespace
{
	void F4SEAPI OnF4SEMessage(F4SE::MessagingInterface::Message* a_message)
	{
		if (!a_message) {
			return;
		}

		switch (a_message->type) {
		case F4SE::MessagingInterface::kGameDataReady:
			FineZoom3::InstallInputHandler();
			FineZoom3::NodeDebugUI::Initialize();
			break;
		case F4SE::MessagingInterface::kPostLoadGame:
			FineZoom3::NodeDebugUI::CreateView();
			break;
		case F4SE::MessagingInterface::kNewGame:
			FineZoom3::ResetZoomState();
			FineZoom3::NodeDebugUI::Reset();
			FineZoom3::NodeDebugUI::CreateView();
			break;
		case F4SE::MessagingInterface::kPreLoadGame:
			FineZoom3::ResetZoomState();
			FineZoom3::NodeDebugUI::Reset();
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
	const auto* messaging = F4SE::GetMessagingInterface();
	if (!messaging) {
		logger::critical("Failed to register plugin messaging listener: F4SE interface is unavailable");
		return false;
	}
	if (!messaging->RegisterListener(OnF4SEMessage)) {
		logger::critical("Failed to register plugin messaging listener");
		return false;
	}

	logger::info("fine_zoom_3: F4SE Load succeeded");
	return true;
}
