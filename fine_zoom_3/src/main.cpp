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

	const auto runtime = a_f4se->RuntimeVersion();
	logger::info("Detected Fallout 4 runtime {}", runtime.string());
	if (runtime < F4SE::RUNTIME_1_10_162) {
		logger::critical("Unsupported Fallout 4 runtime {}", runtime.string());
		return false;
	}

	return true;
}

extern "C" DLLEXPORT bool F4SEAPI F4SEPlugin_Load(const F4SE::LoadInterface* a_f4se)
{
	F4SE::Init(a_f4se);
	logger::info("fine_zoom_3: F4SE Load succeeded");
	return true;
}
