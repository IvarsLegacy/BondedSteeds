#include "tracker.h"
#include "perf.h"
#include "settings.h"
#include "stable.h"
#include "trample.h"

#include <map>
#include <mutex>
#include <thread>

namespace BS
{
	// ---------------------------------------------------------------- riding XP
	// Once a second (on the game thread): if the player rides a horse of the stable, the distance the horse moved
	// counts as XP (1 XP per 100 units, x1.5 at a gallop). Teleports (>3000 units in a second) do not count.
	// 11.12. perf pass: the tick is only scheduled while the player rides (Trample::PlayerMounted, refreshed every
	// 250 ms) plus once more after dismounting (resets the last position), not every second on foot.
	static RE::FormID g_lastHorse = 0;
	static RE::NiPoint3 g_lastPos{};
	static std::atomic_bool g_rideActive{ false };  // the last RideTick saw the player mounted

	static void RideTick()
	{
		Perf::Scope perf("tracker.ride");
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Is3DLoaded()) return;
		RE::NiPointer<RE::Actor> mount;
		if (!player->GetMount(mount) || !mount) {
			g_lastHorse = 0;
			g_rideActive = false;
			return;
		}
		g_rideActive = true;
		auto& stable = Stable::Get();
		std::scoped_lock l(stable.lock);
		Horse* h = stable.Find(mount.get());
		// runde4b (user decision 11.12.): riding never adds a horse to the stable - only the player does (hold Activate at
		// the horse / Call Horse on its back -> Take into your stable, or + Add nearby horse)
		if (!h) {
			g_lastHorse = 0;
			return;
		}
		auto pos = mount->GetPosition();
		if (g_lastHorse == h->ref) {
			float d = pos.GetDistance(g_lastPos);
			if (d > 1.0f && d < 3000.0f) {
				float xp = d / 100.0f;
				if (mount->AsActorState()->IsSprinting()) xp *= 1.5f;
				stable.AddXP(*h, xp, true);
			}
		}
		g_lastHorse = h->ref;
		g_lastPos = pos;
	}

	void StartRideTracker()
	{
		static std::atomic_bool started{ false };
		if (started.exchange(true)) return;
		std::thread([] {
			for (;;) {
				std::this_thread::sleep_for(std::chrono::seconds(1));
				if (!Trample::PlayerMounted() && !g_rideActive.load(std::memory_order_relaxed)) continue;  // on foot: nothing to track
				if (auto t = SKSE::GetTaskInterface()) t->AddTask(RideTick);
			}
		}).detach();
	}

	// ---------------------------------------------------------------- saddlebag limit
	// Transfers into a saddlebag are collected; shortly afterwards one check per bag gives back the most recently added
	// items until the bag is under its limit again (several transfers in the same moment are handled together).
	struct Pending
	{
		RE::FormID   item;
		std::int32_t count;
	};
	static std::mutex g_bagLock;
	static std::map<RE::FormID, std::vector<Pending>> g_bagPending;

	static void CheckBag(RE::FormID bagID)
	{
		Perf::Scope perf("bags.check");
		std::vector<Pending> added;
		{
			std::scoped_lock l(g_bagLock);
			added = std::move(g_bagPending[bagID]);
			g_bagPending.erase(bagID);
		}
		float cap = -1.0f;
		{
			auto& stable = Stable::Get();
			std::scoped_lock l(stable.lock);
			for (auto& h : stable.horses)
				if (h.bag == bagID) cap = Stable::BagCapacity(h);
		}
		auto bag = RE::TESForm::LookupByID<RE::TESObjectREFR>(bagID);
		if (!bag || cap < 0.0f) return;
		float weight = 0.0f;
		std::map<RE::FormID, std::int32_t> have;
		for (auto& [obj, data] : bag->GetInventory()) {
			if (!obj || data.first <= 0) continue;
			weight += obj->GetWeight() * static_cast<float>(data.first);
			have[obj->GetFormID()] = data.first;
		}
		if (weight <= cap + 0.001f) return;
		auto player = RE::PlayerCharacter::GetSingleton();
		for (auto it = added.rbegin(); it != added.rend() && weight > cap + 0.001f; ++it) {
			auto item = RE::TESForm::LookupByID<RE::TESBoundObject>(it->item);
			if (!item) continue;
			std::int32_t avail = (std::min)(it->count, have[it->item]);
			float w = item->GetWeight();
			if (avail <= 0 || w <= 0.0f) continue;
			std::int32_t back = (std::min)(avail, static_cast<std::int32_t>(std::ceil((weight - cap) / w - 0.0001f)));
			if (back <= 0) continue;
			bag->RemoveItem(item, back, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, player);
			have[it->item] -= back;
			weight -= w * static_cast<float>(back);
		}
		RE::DebugNotification(std::format("The saddlebags are full ({:.0f}/{:.0f} carry weight).", weight, cap).c_str());
	}

	class BagWatcher : public RE::BSTEventSink<RE::TESContainerChangedEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* e, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
		{
			if (!e || !Settings::Get().saddlebagLimit || e->oldContainer != 0x14 || !e->newContainer || e->itemCount <= 0) return RE::BSEventNotifyControl::kContinue;
			Perf::Scope perf("bags.event");  // only transfers out of the player's inventory get here
			bool isBag = false;
			{
				auto& stable = Stable::Get();
				std::scoped_lock l(stable.lock);
				for (auto& h : stable.horses)
					if (h.bag == e->newContainer) isBag = true;
			}
			if (!isBag) return RE::BSEventNotifyControl::kContinue;
			RE::FormID bagID = e->newContainer;
			bool first;
			{
				std::scoped_lock l(g_bagLock);
				auto& v = g_bagPending[bagID];
				first = v.empty();
				v.push_back({ e->baseObj, e->itemCount });
			}
			if (first) {
				std::thread([bagID] {
					std::this_thread::sleep_for(std::chrono::milliseconds(250));
					SKSE::GetTaskInterface()->AddTask([bagID] { CheckBag(bagID); });
				}).detach();
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	void RegisterEvents()
	{
		static BagWatcher watcher;
		if (auto src = RE::ScriptEventSourceHolder::GetSingleton())
			src->AddEventSink<RE::TESContainerChangedEvent>(&watcher);
	}

	// ---------------------------------------------------------------- feeding
	// Horse Feed (crafted at a cooking pot) is the real food; apples, carrots, cabbage and wheat work a little.
	// XP from feeding is capped per horse and in-game day.
	struct Food
	{
		RE::FormID  id;
		const char* plugin;
		float       xp;
		float       restore;
	};

	std::string Feed(RE::Actor* horse)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		auto& stable = Stable::Get();
		std::scoped_lock l(stable.lock);
		Horse* h = stable.Find(horse);
		if (!h || !player) return "This horse is not in your stable.";
		static const Food foods[] = {
			{ 0x810, "BondedSteeds.esp", 40.0f, 150.0f },  // Horse Feed
			{ 0x64B40, "Skyrim.esm", 15.0f, 60.0f },       // carrot
			{ 0x64B2E, "Skyrim.esm", 12.0f, 50.0f },       // red apple
			{ 0x64B2F, "Skyrim.esm", 12.0f, 50.0f },       // green apple
			{ 0x64B3F, "Skyrim.esm", 10.0f, 40.0f },       // cabbage
			{ 0x4B0BA, "Skyrim.esm", 6.0f, 25.0f },        // wheat
		};
		// resolved once per session (LookupFormID with a plugin name walks the whole file list); load-order independent
		static const auto ids = [&] {
			std::array<RE::FormID, std::size(foods)> out{};
			auto dh = RE::TESDataHandler::GetSingleton();
			for (std::size_t i = 0; dh && i < out.size(); ++i) out[i] = dh->LookupFormID(foods[i].id, foods[i].plugin);
			return out;
		}();
		auto counts = player->GetInventoryCounts();
		for (std::size_t fi = 0; fi < std::size(foods); ++fi) {
			const auto& f = foods[fi];
			auto id = ids[fi];
			if (!id) continue;
			RE::TESBoundObject* obj = nullptr;
			for (auto& [o, n] : counts)
				if (o && o->GetFormID() == id && n > 0) obj = o;
			if (!obj) continue;
			player->RemoveItem(obj, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			auto avo = horse->AsActorValueOwner();
			avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, f.restore);
			avo->RestoreActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kStamina, f.restore);
			float day = std::floor(RE::Calendar::GetSingleton()->GetDaysPassed());
			if (h->fedDay != day) {
				h->fedDay = day;
				h->fedXP = 0.0f;
			}
			float cap = Settings::Get().feedDailyCap;
			float gain = std::clamp(cap - h->fedXP, 0.0f, f.xp);
			h->fedXP += gain;
			stable.AddXP(*h, gain, true);
			std::string name = horse->GetDisplayFullName();
			if (gain <= 0.0f) return std::format("{} enjoys the {}, but has learned enough for today.", name, obj->GetName());
			return std::format("{} enjoys the {} (+{:.0f} XP).", name, obj->GetName(), gain * Settings::Get().xpMult);
		}
		return "You have nothing your horse would eat (Horse Feed, carrots, apples, cabbage or wheat).";
	}
}
