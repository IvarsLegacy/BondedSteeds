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

	static std::set<RE::FormID> ProtectedRefs()
	{
		std::set<RE::FormID> out;
		auto q = ProtectQuest();
		if (!q) return out;
		RE::BSReadLockGuard l(q->aliasAccessLock);
		for (auto& [id, handle] : q->refAliasMap)
			if (auto r = handle.get()) out.insert(r->GetFormID());
		return out;
	}

	static void ProtectedDispatch(RE::Actor* a, bool on)
	{
		auto vm = RE::SkyrimVM::GetSingleton();
		if (!vm || !vm->impl || !a) return;
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		auto args = RE::MakeFunctionArguments(static_cast<RE::Actor*>(a), static_cast<bool>(on));
		vm->impl->DispatchStaticCall("BS_Actions"sv, "Protect"sv, args, cb);
	}

	// the same request (horse, on/off) is sent to Papyrus again only after 15 s: normally the alias is set before the
	// next 3 s check; when it cannot be (all 32 aliases taken, quest not running) it is no longer retried every 3 s
	struct Sent
	{
		bool                                  on;
		std::chrono::steady_clock::time_point at;
	};
	static std::unordered_map<RE::FormID, Sent> g_sent;

	static void Protect()
	{
		Perf::Scope perf("companion.protect");
		bool on = Settings::Get().protect;
		auto prot = ProtectedRefs();
		std::vector<std::pair<RE::Actor*, bool>> todo;
		{
			auto& st = Stable::Get();
			std::scoped_lock l(st.lock);
			for (auto& h : st.horses) {
				auto a = ActorOf(h.ref);
				if (!a || a->IsDead()) continue;
				bool is = prot.contains(h.ref);
				if (on != is) todo.emplace_back(a, on);
			}
			for (auto id : prot)  // horses that left the stable are taken out again
				if (!st.FindByRef(id))
					if (auto a = RE::TESForm::LookupByID<RE::Actor>(id)) todo.emplace_back(a, false);
		}
		const auto now = std::chrono::steady_clock::now();
		std::erase_if(g_sent, [&](const auto& e) { return now - e.second.at > std::chrono::seconds(15); });
		for (auto& [a, v] : todo) {
			auto [it, fresh] = g_sent.try_emplace(a->GetFormID(), Sent{ v, now });
			if (!fresh) {
				if (it->second.on == v) continue;  // sent recently, Papyrus is still on it (or cannot do it)
				it->second = Sent{ v, now };
			}
			ProtectedDispatch(a, v);
		}
	}

	void Start()
	{
		static MenuSink menu;
		static TravelSink travel;
		if (auto ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(&menu);
		if (auto src = RE::ScriptEventSourceHolder::GetSingleton()) src->AddEventSink<RE::TESFastTravelEndEvent>(&travel);
		static std::atomic_bool started{ false };
		if (started.exchange(true)) return;
		std::thread([] {
			for (;;) {
				std::this_thread::sleep_for(std::chrono::seconds(3));
				if (auto t = SKSE::GetTaskInterface()) t->AddTask(Protect);
			}
		}).detach();
	}
}
