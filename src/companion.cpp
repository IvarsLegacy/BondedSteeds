#include "companion.h"
#include "perf.h"
#include "settings.h"
#include "stable.h"

#include <set>
#include <thread>
#include <unordered_map>

namespace BS::Companion
{
	// 11.12. perf pass: looked up once per session - also when the plugin is missing (before, a failed lookup was
	// repeated on every call: every menu row, every 3 s protection check, each one a walk over the whole file list)
	static RE::TESQuest* FollowQuest()
	{
		static RE::TESQuest* const q = [] {
			auto dh = RE::TESDataHandler::GetSingleton();
			return dh ? dh->LookupForm<RE::TESQuest>(0x830, "BondedSteeds.esp") : nullptr;
		}();
		return q;
	}

	RE::Actor* FollowingHorse()
	{
		auto q = FollowQuest();
		if (!q) return nullptr;
		RE::BSReadLockGuard l(q->aliasAccessLock);
		auto it = q->refAliasMap.find(0);
		if (it == q->refAliasMap.end()) return nullptr;
		auto ref = it->second.get();
		return ref ? ref->As<RE::Actor>() : nullptr;
	}

	bool IsFollowing(RE::Actor* horse) { return horse && FollowingHorse() == horse; }

	void DispatchHorse(const char* fn, RE::Actor* horse)
	{
		auto vm = RE::SkyrimVM::GetSingleton();
		if (!vm || !vm->impl || !horse) return;
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		auto args = RE::MakeFunctionArguments(static_cast<RE::Actor*>(horse));
		vm->impl->DispatchStaticCall("BS_Actions"sv, fn, args, cb);
	}

	// ------------------------------------------------------------ fast travel
	// When the map opens, the horse that should come along is remembered: the following horse, otherwise the last
	// ridden horse of the stable if it is close by. After the fast travel it is brought behind the player.
	static RE::FormID g_travelHorse = 0;

	static RE::Actor* NearbyRiddenHorse()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		auto last = player ? player->GetInfoRuntimeData().lastRiddenMount.get() : RE::NiPointer<RE::Actor>{};
		if (!last || last->IsDead() || !last->Is3DLoaded()) return nullptr;
		{
			auto& st = Stable::Get();
			std::scoped_lock l(st.lock);
			if (!st.Find(last.get())) return nullptr;
		}
		if (last->GetPosition().GetDistance(player->GetPosition()) > 4000.0f) return nullptr;
		return last.get();
	}

	class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
		{
			if (e && e->opening && e->menuName == RE::MapMenu::MENU_NAME) {
				SKSE::GetTaskInterface()->AddTask([] {
					Perf::Scope perf("companion.mapOpen");
					RE::Actor* h = FollowingHorse();
					if (!h) h = NearbyRiddenHorse();
					g_travelHorse = h ? h->GetFormID() : 0;
				});
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	class TravelSink : public RE::BSTEventSink<RE::TESFastTravelEndEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(const RE::TESFastTravelEndEvent*, RE::BSTEventSource<RE::TESFastTravelEndEvent>*) override
		{
			RequestProtect(3000);  // the cells changed: protection is checked once the new place has loaded
			RE::FormID id = g_travelHorse;
			g_travelHorse = 0;
			if (!id || !Settings::Get().travel) return RE::BSEventNotifyControl::kContinue;
			std::thread([id] {
				std::this_thread::sleep_for(std::chrono::milliseconds(2500));
				SKSE::GetTaskInterface()->AddTask([id] {
					Perf::Scope perf("companion.travel");
					if (auto h = RE::TESForm::LookupByID<RE::Actor>(id)) DispatchHorse("Bring", h);
				});
			}).detach();
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// ------------------------------------------------------------ protection
	// Horses of the stable are put into the essential aliases of BS_ProtectQuest (Papyrus BS_Actions.Protect), so
	// they are knocked out instead of killed. Switched off: they are taken out again.
	static RE::TESQuest* ProtectQuest()
	{
		static RE::TESQuest* const q = [] {
			auto dh = RE::TESDataHandler::GetSingleton();
			return dh ? dh->LookupForm<RE::TESQuest>(0x831, "BondedSteeds.esp") : nullptr;
		}();
		return q;
	}

	// 23.12.: horses of the stable that do not follow wait where you left them (BS_StayQuest, vanilla DoNothing package)
	static RE::TESQuest* StayQuest()
	{
		static RE::TESQuest* const q = [] {
			auto dh = RE::TESDataHandler::GetSingleton();
			return dh ? dh->LookupForm<RE::TESQuest>(0x834, "BondedSteeds.esp") : nullptr;
		}();
		return q;
	}

	static std::set<RE::FormID> AliasRefs(RE::TESQuest* q)
	{
		std::set<RE::FormID> out;
		if (!q) return out;
		RE::BSReadLockGuard l(q->aliasAccessLock);
		for (auto& [id, handle] : q->refAliasMap)
			if (auto r = handle.get()) out.insert(r->GetFormID());
		return out;
	}

	static std::set<RE::FormID> ProtectedRefs() { return AliasRefs(ProtectQuest()); }

	static void ProtectedDispatch(RE::Actor* a, bool on, std::string_view fn = "Protect"sv)
	{
		auto vm = RE::SkyrimVM::GetSingleton();
		if (!vm || !vm->impl || !a) return;
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		auto args = RE::MakeFunctionArguments(static_cast<RE::Actor*>(a), static_cast<bool>(on));
		vm->impl->DispatchStaticCall("BS_Actions"sv, RE::BSFixedString(fn), args, cb);
	}

	// the same request (horse, on/off) is sent to Papyrus again only after 15 s: normally the alias is set before the
	// next 3 s check; when it cannot be (all 32 aliases taken, quest not running) it is no longer retried every 3 s
	struct Sent
	{
		bool                                  on;
		std::chrono::steady_clock::time_point at;
	};
	static std::unordered_map<RE::FormID, Sent> g_sent;
	static std::unordered_map<RE::FormID, Sent> g_sentStay;

	// returns true when Papyrus was asked to change something
	static bool Protect()
	{
		Perf::Scope perf("companion.protect");
		bool on = Settings::Get().protect;
		auto prot = ProtectedRefs();
		auto stay = AliasRefs(StayQuest());
		auto following = FollowingHorse();
		std::vector<std::pair<RE::Actor*, bool>> todo, todoStay;
		{
			auto& st = Stable::Get();
			std::scoped_lock l(st.lock);
			for (auto& h : st.horses) {
				auto a = ActorOf(h.ref);
				if (!a || a->IsDead()) continue;
				bool is = prot.contains(h.ref);
				if (on != is) todo.emplace_back(a, on);
				bool wait = a != following;  // every horse of the stable waits where it is, except the following one
				if (wait != stay.contains(h.ref)) todoStay.emplace_back(a, wait);
			}
			for (auto id : prot)  // horses that left the stable are taken out again
				if (!st.FindByRef(id))
					if (auto a = RE::TESForm::LookupByID<RE::Actor>(id)) todo.emplace_back(a, false);
			for (auto id : stay)
				if (!st.FindByRef(id))
					if (auto a = RE::TESForm::LookupByID<RE::Actor>(id)) todoStay.emplace_back(a, false);
		}
		const auto now = std::chrono::steady_clock::now();
		bool sent = false;
		auto send = [&](auto& list, auto& sentMap, std::string_view fn) {
			std::erase_if(sentMap, [&](const auto& e) { return now - e.second.at > std::chrono::seconds(15); });
			for (auto& [a, v] : list) {
				auto [it, fresh] = sentMap.try_emplace(a->GetFormID(), Sent{ v, now });
				if (!fresh) {
					if (it->second.on == v) continue;  // sent recently, Papyrus is still on it (or cannot do it)
					it->second = Sent{ v, now };
				}
				ProtectedDispatch(a, v, fn);
				sent = true;
			}
		};
		send(todo, g_sent, "Protect"sv);
		send(todoStay, g_sentStay, "Stay"sv);
		return sent;
	}

	void Start()
	{
		static MenuSink menu;
		static TravelSink travel;
		if (auto ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(&menu);
		if (auto src = RE::ScriptEventSourceHolder::GetSingleton()) src->AddEventSink<RE::TESFastTravelEndEvent>(&travel);
		static std::atomic_bool started{ false };
		if (started.exchange(true)) return;
		// 23.12.: no 3 s loop any more - Protect runs when something can change it (RequestProtect)
	}

	// Protect runs on the game thread when something can change the result: a game was loaded or started, a horse joined
	// or left the stable, the setting was switched, after fast travel. Several requests in a row become one run. When a
	// run had to ask Papyrus for a change, one more run follows 16 s later: if the alias did not take it, the request
	// is sent once more (after the 15 s resend rule), then it waits for the next event.
	static std::atomic_bool g_protectQueued{ false };

	static void RunProtect(bool followUp);

	static void QueueProtect(bool followUp, int delayMs)
	{
		if (!followUp && g_protectQueued.exchange(true)) return;  // a run is already on its way
		auto go = [followUp] {
			if (auto t = SKSE::GetTaskInterface()) t->AddTask([followUp] { RunProtect(followUp); });
		};
		if (delayMs <= 0) {
			go();
			return;
		}
		std::thread([go, delayMs] {  // one-shot delay, not a loop
			std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
			go();
		}).detach();
	}

	static void RunProtect(bool followUp)
	{
		if (!followUp) g_protectQueued = false;
		if (Protect() && !followUp) QueueProtect(true, 16000);
	}

	void RequestProtect(int delayMs) { QueueProtect(false, delayMs); }
}
