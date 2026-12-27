#include "Bump.h"
#include "Menu.h"
#include "Settings.h"
#include "Sounds.h"

namespace
{
	void SetupLog()
	{
		auto path = SKSE::log::log_directory();
		if (!path) {
			return;
		}
		*path /= "SprintBump.log";
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
		auto log = std::make_shared<spdlog::logger>("log", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_message)
	{
		switch (a_message->type) {
		case SKSE::MessagingInterface::kDataLoaded:
			Settings::Load();
			if (!std::filesystem::exists("Data/SKSE/Plugins/SprintBump.ini")) {
				Settings::Save();  // создать INI при первом запуске
			}
			Menu::Register();
			Bump::Install();
			Sounds::Reload();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			Bump::Reset();
			break;
		case SKSE::MessagingInterface::kSaveGame:
			Bump::BeforeSave();
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	SetupLog();
	SKSE::log::info("SprintBump 1.6 loaded");
	return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
