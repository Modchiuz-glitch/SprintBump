#include "Sway.h"
#include "Settings.h"

namespace
{
	using Clock = std::chrono::steady_clock;

	Clock::time_point started{};
	float             strength{ 0.0f };
	float             direction{ 1.0f };  // +1 задело правое плечо, -1 левое

	// Что мы записали в кость в прошлый раз и что там было до нас
	struct Saved
	{
		RE::NiAVObject* node{ nullptr };
		RE::NiMatrix3   original;
		RE::NiMatrix3   written;
	};
	Saved saved[2][3];  // [вид: от третьего / первого лица][кость]

	// Добавляет поворот в мировых осях, не завися от локальных осей кости
	void Turn(RE::NiAVObject* a_root, const char* a_name, Saved& a_saved, const RE::NiMatrix3& a_world)
	{
		const auto node = a_root->GetObjectByName(a_name);
		if (!node || !node->parent) {
			return;
		}
		// если анимация не обновила кость, не накапливаем поворот
		if (a_saved.node == node && node->local.rotate == a_saved.written) {
			node->local.rotate = a_saved.original;
		}
		const auto parent = node->parent->world.rotate;
		a_saved.node = node;
		a_saved.original = node->local.rotate;
		node->local.rotate = parent.Transpose() * (a_world * (parent * node->local.rotate));
		a_saved.written = node->local.rotate;

		RE::NiUpdateData data;
		node->Update(data);
	}

	void Apply(RE::PlayerCharacter* a_player)
	{
		if (strength <= 0.0f) {
			return;
		}
		const float total = static_cast<float>(Settings::swayMs.load()) / 1000.0f;
		const float time = std::chrono::duration<float>(Clock::now() - started).count();
		const bool  over = time >= total || a_player->IsInRagdollState();
		// резкий рывок назад и затухающий возврат; в конце угол равен нулю
		const float t = over ? 1.0f : time / total;
		const float wave = std::sin(t * 9.4247780f) * (1.0f - t) * (1.0f - t);
		const float amount = over ? 0.0f : wave * strength * 0.45f;  // радианы при 100%

		const float yaw = a_player->GetAngleZ();
		const float c = std::cos(amount * 0.5f);
		const float s = std::sin(amount * 0.5f);
		const float cy = std::cos(yaw);
		const float sy = std::sin(yaw);

		// поворот корпуса вокруг вертикали: задетое плечо уходит назад
		const float a = -direction * amount;
		const RE::NiMatrix3 twist{
			{ std::cos(a), -std::sin(a), 0.0f },
			{ std::sin(a), std::cos(a), 0.0f },
			{ 0.0f, 0.0f, 1.0f }
		};
		// легкий наклон назад: поворот вокруг оси "вправо" игрока (cos, -sin, 0)
		const float w = c;
		const float x = cy * s;
		const float y = -sy * s;
		const RE::NiMatrix3 lean{
			{ 1.0f - 2.0f * y * y, 2.0f * x * y, 2.0f * y * w },
			{ 2.0f * x * y, 1.0f - 2.0f * x * x, -2.0f * x * w },
			{ -2.0f * y * w, 2.0f * x * w, 1.0f - 2.0f * (x * x + y * y) }
		};

		for (int view = 0; view < 2; ++view) {
			const auto root = a_player->Get3D(view == 1);
			if (!root) {
				continue;
			}
			// от первого лица корпус не трогаем, чтобы не дергать камеру дважды
			if (view == 0) {
				Turn(root, "NPC Spine2 [Spn2]", saved[view][0], lean * twist);
			}
			const char* shoulder = direction > 0.0f ? "NPC R Clavicle [RClv]" : "NPC L Clavicle [LClv]";
			const char* other = direction > 0.0f ? "NPC L Clavicle [LClv]" : "NPC R Clavicle [RClv]";
			Turn(root, shoulder, saved[view][1], twist);
			Turn(root, other, saved[view][2], lean);
		}
		if (over) {
			strength = 0.0f;
			for (auto& view : saved) {
				for (auto& bone : view) {
					bone = {};
				}
			}
		}
	}

	struct AnimationHook
	{
		static void thunk(RE::PlayerCharacter* a_player, float a_delta)
		{
			func(a_player, a_delta);
			Apply(a_player);
		}
		static inline REL::Relocation<decltype(thunk)> func;
	};
}

namespace Sway
{
	void Install()
	{
		REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
		AnimationHook::func = vtbl.write_vfunc(0x7D, AnimationHook::thunk);
		SKSE::log::info("Animation hook installed");
	}

	void Start(bool a_sprint, float a_side)
	{
		const int percent = a_sprint ? Settings::swaySprint.load() : Settings::swayRun.load();
		if (!Settings::sway || percent == 0) {
			return;
		}
		strength = static_cast<float>(percent) / 100.0f;
		direction = a_side >= 0.0f ? 1.0f : -1.0f;
		started = Clock::now();
	}

	void Reset()
	{
		strength = 0.0f;
		for (auto& view : saved) {
			for (auto& bone : view) {
				bone = {};
			}
		}
	}
}
