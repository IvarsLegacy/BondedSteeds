// Bonded Steeds - riding checks without polling (23.12.2026, user rule: no timers that keep querying the game).
// Until 22.12. two own threads woke the game thread all the time: a mount check 4 times a second (20 times while riding)
// and the riding XP once a second. Now:
// - on foot nothing runs at all;
// - mounting: every animation event of the player whose name contains "horse" or "mount" leads to one mount check
//   (plus one more 1.5 s later, in case the event comes before the game has set the mount); after loading a save
//   OnGameLoaded checks once;
// - while mounted the checks run from the player's own update (game thread, no thread, no task queue);
// - dismounting is seen by the next check (Trample::Tick resets its state and hides the horse bars).
#include "ride.h"
#include "perf.h"
#include "trample.h"
#include "tracker.h"

#include <set>
#include <thread>

namespace BS::Ride
{
	using Clock = std::chrono::steady_clock;

	static std::atomic_bool g_riding{ false };
	static Clock::time_point g_nextTick{};
	static Clock::time_point g_nextRide{};

	bool Riding() { return g_riding.load(std::memory_order_relaxed); }

	// game thread only
	static void Check(const char* why)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player) return;
		RE::NiPointer<RE::Actor> mount;
		const bool mounted = player->GetMount(mount) && mount;
		const bool was = g_riding.exchange(mounted);
		if (mounted == was) return;
		if (mounted) {
			logger::info("ride: mounted {} [{:08X}] - riding checks on ({})", mount->GetDisplayFullName(), mount->GetFormID(), why);
			g_nextTick = g_nextRide = Clock::now();
		} else {
			logger::info("ride: on foot - riding checks off ({})", why);
			Trample::Tick();  // resets the gallop state, hides the horse bars
			RideTick();       // forgets the last position
		}
	}

	static std::atomic_bool g_checkQueued{ false };
	static std::atomic_bool g_lateQueued{ false };

	static void QueueCheck(const char* why)
	{
		if (!g_checkQueued.exchange(true)) {
			if (auto t = SKSE::GetTaskInterface()) t->AddTask([why] { g_checkQueued = false; Check(why); });
		}
		if (!g_lateQueued.exchange(true)) {
			std::thread([why] {  // one-shot delay, not a loop
				std::this_thread::sleep_for(std::chrono::milliseconds(1500));
				if (auto t = SKSE::GetTaskInterface()) t->AddTask([why] { g_lateQueued = false; Check(why); });
			}).detach();
		}
	}

	static bool Contains(std::string_view s, std::string_view what)
	{
		return std::search(s.begin(), s.end(), what.begin(), what.end(), [](char a, char b) {
			return std::tolower(static_cast<unsigned char>(a)) == b;
		}) != s.end();
	}

	// animation events of the player (may arrive on an animation thread: only a task is queued here)
	class GraphSink : public RE::BSTEventSink<RE::BSAnimationGraphEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(const RE::BSAnimationGraphEvent* e, RE::BSTEventSource<RE::BSAnimationGraphEvent>*) override
		{
			if (!e || e->tag.empty()) return RE::BSEventNotifyControl::kContinue;
			std::string_view tag = e->tag.c_str();
			if (Contains(tag, "horse") || Contains(tag, "mount")) {
				static std::mutex m;
				static std::set<std::string> seen;  // every event name is written to the log once
				{
					std::scoped_lock l(m);
					if (seen.size() < 40 && seen.emplace(tag).second) logger::info("ride: player animation event '{}'", tag);
				}
				QueueCheck("animation event");
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};
	static GraphSink g_graphSink;

	static void SinkPlayerGraph()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		if (player && player->AddAnimationGraphEventSink(&g_graphSink)) logger::info("ride: listening to the player's animation events");
	}

	// the player's 3D (and with it the animation graph) is built again after loads, race changes, werewolf etc.
	class LoadedSink : public RE::BSTEventSink<RE::TESObjectLoadedEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* e, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
		{
			if (e && e->loaded && e->formID == 0x14) {
				if (auto t = SKSE::GetTaskInterface()) t->AddTask([] { SinkPlayerGraph(); Check("player 3D loaded"); });
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	struct PlayerUpdateHook
	{
		static void Update(RE::PlayerCharacter* self, float delta)
		{
			original(self, delta);
			if (!g_riding.load(std::memory_order_relaxed)) return;  // on foot: nothing
			const auto now = Clock::now();
			if (now >= g_nextTick) {
				Trample::Tick();
				g_nextTick = now + std::chrono::milliseconds(Trample::IntervalMs());
				if (!Trample::PlayerMounted()) {
					Check("dismount seen by the riding check");
					return;
				}
			}
			if (now >= g_nextRide) {
				g_nextRide = now + std::chrono::seconds(1);
				RideTick();
			}
		}
		static inline REL::Relocation<decltype(Update)> original;
	};

	void Install()
	{
		REL::Relocation<std::uintptr_t> pc{ RE::PlayerCharacter::VTABLE[0] };
		PlayerUpdateHook::original = pc.write_vfunc(0xAD, PlayerUpdateHook::Update);
		static LoadedSink loaded;
		if (auto src = RE::ScriptEventSourceHolder::GetSingleton()) src->AddEventSink<RE::TESObjectLoadedEvent>(&loaded);
		logger::info("ride: player update hook installed (riding checks only while mounted)");
	}

	void OnGameLoaded()
	{
		g_riding = false;
		SinkPlayerGraph();
		Check("game loaded");
		QueueCheck("game loaded");  // once more 1.5 s later, when the mount may only now be set
	}
}
