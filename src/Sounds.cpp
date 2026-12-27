// Отдельная единица компиляции без CommonLib: здесь нужен Windows API (XAudio2).
// XAudio2 из Windows SDK требует Windows 8+, а проект по умолчанию собирается под 7
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <xaudio2.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <random>
#include <string>
#include <vector>

#include "Sounds.h"

namespace
{
	constexpr const char* kFolder = "Data/SKSE/Plugins/SprintBump/Sounds";
	constexpr const char* kNames[3][2] = {
		{ "npc_stagger", "npc_ragdoll" },
		{ "small_stagger", "small_ragdoll" },
		{ "large_stagger", "large_stagger" }
	};

	struct Wave
	{
		std::vector<std::uint8_t> format;  // WAVEFORMATEX или WAVEFORMATEXTENSIBLE
		std::vector<std::uint8_t> data;
	};

	std::mutex                        lock;
	std::vector<Wave>                 waves[3][2];
	std::vector<IXAudio2SourceVoice*> voices;
	IXAudio2*                         engine = nullptr;
	IXAudio2MasteringVoice*           master = nullptr;

	bool ReadWave(const std::filesystem::path& a_path, Wave& a_wave)
	{
		std::ifstream file(a_path, std::ios::binary);
		const std::vector<std::uint8_t> bytes{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
		if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
			return false;
		}
		for (std::size_t pos = 12; pos + 8 <= bytes.size();) {
			std::uint32_t size = 0;
			std::memcpy(&size, bytes.data() + pos + 4, 4);
			const std::size_t begin = pos + 8;
			if (size > bytes.size() - begin) {
				break;
			}
			if (std::memcmp(bytes.data() + pos, "fmt ", 4) == 0) {
				a_wave.format.assign(bytes.begin() + begin, bytes.begin() + begin + size);
			} else if (std::memcmp(bytes.data() + pos, "data", 4) == 0) {
				a_wave.data.assign(bytes.begin() + begin, bytes.begin() + begin + size);
			}
			pos = begin + size + (size & 1);
		}
		if (a_wave.format.size() < 16 || a_wave.data.empty()) {
			return false;
		}
		a_wave.format.resize(std::max(a_wave.format.size(), sizeof(WAVEFORMATEX)), 0);
		return true;
	}

	bool StartEngine()
	{
		if (master) {
			return true;
		}
		if (!engine && FAILED(XAudio2Create(&engine, 0, XAUDIO2_DEFAULT_PROCESSOR))) {
			engine = nullptr;
			return false;
		}
		if (FAILED(engine->CreateMasteringVoice(&master))) {
			master = nullptr;
			return false;
		}
		return true;
	}

	// Отыгравшие голоса удаляем
	void Cleanup()
	{
		for (auto it = voices.begin(); it != voices.end();) {
			XAUDIO2_VOICE_STATE state{};
			(*it)->GetState(&state);
			if (state.BuffersQueued == 0) {
				(*it)->DestroyVoice();
				it = voices.erase(it);
			} else {
				++it;
			}
		}
	}

	void StopAll()
	{
		for (const auto voice : voices) {
			voice->DestroyVoice();
		}
		voices.clear();
	}
}

namespace Sounds
{
	void Reload()
	{
		const std::lock_guard guard{ lock };
		StopAll();  // голоса читают из буферов, которые сейчас освободим
		for (auto& group : waves) {
			for (auto& list : group) {
				list.clear();
			}
		}
		std::error_code error;
		std::filesystem::create_directories(kFolder, error);
		for (std::filesystem::directory_iterator it{ kFolder, error }, end; !error && it != end; it.increment(error)) {
			auto name = it->path().filename().u8string();
			std::string lower(name.begin(), name.end());
			std::transform(lower.begin(), lower.end(), lower.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (lower.size() < 4 || lower.compare(lower.size() - 4, 4, ".wav") != 0) {
				continue;
			}
			for (int group = 0; group < 3; ++group) {
				// у крупных существ только удар
				for (int fall = 0; fall < (group == 2 ? 1 : 2); ++fall) {
					Wave wave;
					if (lower.rfind(kNames[group][fall], 0) == 0 && ReadWave(it->path(), wave)) {
						waves[group][fall].push_back(std::move(wave));
					}
				}
			}
		}
	}

	bool Play(Group a_group, bool a_ragdoll, float a_volume)
	{
		const std::lock_guard guard{ lock };
		const int group = static_cast<int>(a_group);
		const auto& list = waves[group][group == 2 ? 0 : a_ragdoll ? 1 : 0];
		if (list.empty() || !StartEngine()) {
			return false;
		}
		Cleanup();
		static std::mt19937 rng{ std::random_device{}() };
		const auto& wave = list[std::uniform_int_distribution<std::size_t>{ 0, list.size() - 1 }(rng)];

		IXAudio2SourceVoice* voice = nullptr;
		if (FAILED(engine->CreateSourceVoice(&voice, reinterpret_cast<const WAVEFORMATEX*>(wave.format.data())))) {
			return false;
		}
		XAUDIO2_BUFFER buffer{};
		buffer.Flags = XAUDIO2_END_OF_STREAM;
		buffer.AudioBytes = static_cast<UINT32>(wave.data.size());
		buffer.pAudioData = wave.data.data();
		voice->SetVolume(a_volume);
		if (FAILED(voice->SubmitSourceBuffer(&buffer)) || FAILED(voice->Start(0))) {
			voice->DestroyVoice();
			return false;
		}
		voices.push_back(voice);
		return true;
	}
}
