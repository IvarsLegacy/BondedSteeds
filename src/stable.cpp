#include "stable.h"
#include "perf.h"
#include "settings.h"
#include "companion.h"

namespace BS
{
	static const AttrInfo kInfo[kAttrCount] = {
		{ "Speed", "+2% speed per point", 20 },
		{ "Stamina", "+10 stamina per point", 20 },
		{ "Stamina Regen", "+10% stamina regeneration per point", 15 },
		{ "Health", "+15 health per point", 20 },
		{ "Saddlebags", "+30 carry weight in the saddlebags per point", 20 },
		{ "Trample", "more damage and force when running enemies down", 15 },
		{ "Courage", "does not flee from danger (1 point per step, 4 = fearless)", 4 },
		{ "Sure-Footed", "-8% fall damage for horse and rider per point", 10 },
	};
	const AttrInfo& Info(int a) { return kInfo[std::clamp(a, 0, kAttrCount - 1)]; }

	Stable& Stable::Get()
	{
		static Stable s;
		return s;
	}

	RE::Actor* ActorOf(RE::FormID id)
	{
		return id ? RE::TESForm::LookupByID<RE::Actor>(id) : nullptr;
	}

	Horse* Stable::FindByRef(RE::FormID id)
	{
		for (auto& h : horses)
			if (h.ref == id) return &h;
		return nullptr;
	}

	Horse* Stable::Find(const RE::Actor* a) { return a ? FindByRef(a->GetFormID()) : nullptr; }

	bool IsRideable(RE::Actor* a)
	{
		auto base = a ? a->GetActorBase() : nullptr;
		if (!base) return false;
		auto race = base->GetRace();
		return base->HasKeywordString("ActorTypeHorse") || (race && race->HasKeywordString("ActorTypeHorse"));
	}

	bool IsOwnedByPlayer(RE::Actor* a)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!a || !player) return false;
		auto owner = a->GetOwner();
		return owner && (owner == player->GetActorBase() || owner == RE::TESForm::LookupByID<RE::TESFaction>(0x00000DB1));
	}

	// the mod is bound to the player only: horses of followers (any follower framework) and of other NPCs are left alone.
	// Signs: owned by an NPC other than the player, a player teammate, in CurrentFollowerFaction, or ridden by someone else.
	bool BelongsToOther(RE::Actor* a)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!a || !player) return false;
		if (auto owner = a->GetOwner(); owner && owner->Is(RE::FormType::NPC) && owner != player->GetActorBase()) return true;
		if (a->IsPlayerTeammate()) return true;
		if (auto fol = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84E); fol && a->IsInFaction(fol)) return true;
		RE::NiPointer<RE::Actor> rider;
		if (a->GetMountedBy(rider) && rider && rider.get() != player) return true;
		return false;
	}

	bool HeldByOwnerMod(RE::Actor* a)
	{
		return a && a->IsDisabled() && a->extraList.HasType(RE::ExtraDataType::kEnableStateParent);
	}

	int Stable::PruneUnavailable()
	{
		int n = 0;
		for (auto it = horses.begin(); it != horses.end();) {
			auto a = ActorOf(it->ref);
			bool untouched = it->level <= 1 && it->xp <= 0.0f && it->bag == 0 && FreePoints(*it) == TotalPoints(it->level);
			if (a && untouched && HeldByOwnerMod(a)) {
				logger::info("stable: {} {:08X} removed again - disabled by its home mod (not bought there yet), never used", a->GetDisplayFullName(), it->ref);
				if (mainHorse == it->ref) mainHorse = 0;
				it = horses.erase(it);
				++n;
			} else {
				++it;
			}
		}
		if (n) ResolveMain("unavailable horse removed");
		return n;
	}

	RE::Actor* Stable::NearestForeignHorse(float radius)
	{
		Perf::Scope perf("stable.nearestHorse");  // "Add nearby horse" only
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player) return nullptr;
		auto ok = [&](RE::Actor* a) {
			if (!a || a == player || a->IsDead() || a->IsDisabled() || !a->Is3DLoaded() || Find(a) || !IsRideable(a) || BelongsToOther(a)) return false;
			RE::NiPointer<RE::Actor> rider;
			return !(a->GetMountedBy(rider) && rider);
		};
		if (auto pick = RE::CrosshairPickData::GetSingleton()) {  // the horse the player looks at comes first
			auto t = pick->target.get();
			if (auto a = t ? t->As<RE::Actor>() : nullptr; ok(a) && a->GetPosition().GetDistance(player->GetPosition()) < radius) return a;
		}
		RE::Actor* best = nullptr;
		float bestD = radius;
		RE::TES::GetSingleton()->ForEachReferenceInRange(player, radius, [&](RE::TESObjectREFR* r) {
			auto a = r ? r->As<RE::Actor>() : nullptr;
			if (ok(a)) {
				float d = a->GetPosition().GetDistance(player->GetPosition());
				if (d < bestD) { bestD = d; best = a; }
			}
			return RE::BSContainer::ForEachResult::kContinue;
		});
		return best;
	}

	std::vector<RE::Actor*> Stable::OwnedNotInStable()
	{
		Perf::Scope perf("stable.findOwned");  // walks all forms: only when the player presses "Find my horses"
		std::vector<RE::Actor*> found;
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player) return found;
		auto last = player->GetInfoRuntimeData().lastRiddenMount.get();
		const auto& [map, lk] = RE::TESForm::GetAllForms();
		RE::BSReadLockGuard g(lk);
		for (auto& [id, form] : *map) {
			if (!form || form->GetFormType() != RE::FormType::ActorCharacter) continue;
			auto a = static_cast<RE::Actor*>(form);
			if (a == player || a->IsDeleted() || a->IsDead() || !a->GetActorBase() || !IsRideable(a) || Find(a)) continue;
			// runde4: a player-home horse that is not bought yet is owned by the player faction but switched off by its mod
			if (a->IsDisabled() || HeldByOwnerMod(a)) continue;
			if (!(IsOwnedByPlayer(a) || a == last.get()) || BelongsToOther(a)) continue;
			found.push_back(a);
		}
		return found;
	}

	bool Stable::Add(RE::Actor* a, bool notify)
	{
		if (!a || Find(a)) return false;
		Horse h;
		h.ref = a->GetFormID();
		horses.push_back(h);
		ResolveMain("horse joined");  // the first horse becomes main; a new horse never replaces a valid main horse
		a->SetOwner(RE::PlayerCharacter::GetSingleton()->GetActorBase());
		if (notify && Settings::Get().notifications)
			RE::DebugNotification(std::format("{} joins your stable.", a->GetDisplayFullName()).c_str());
		Companion::RequestProtect();  // runs after this call, outside the stable lock
		return true;
	}

	bool Stable::Remove(RE::Actor* a)
	{
		auto it = std::find_if(horses.begin(), horses.end(), [&](const Horse& h) { return a && h.ref == a->GetFormID(); });
		if (it == horses.end()) return false;
		// take the bonuses off again
		Horse copy = *it;
		copy.points.fill(0);
		Apply(copy);
		horses.erase(it);
		if (mainHorse == a->GetFormID()) {
			mainHorse = 0;
			ResolveMain("main horse removed");
		}
		Companion::RequestProtect();
		return true;
	}

	RE::Actor* Stable::ResolveMain(const char* why)
	{
		// runde4: a horse its home mod still keeps disabled (enable parent) can not come - never chosen as a helper
		auto usable = [](RE::Actor* a) { return a && !a->IsDead() && !a->IsDeleted() && !HeldByOwnerMod(a); };
		RE::Actor* cur = nullptr;
		if (mainHorse && FindByRef(mainHorse)) {
			auto form = RE::TESForm::LookupByID(mainHorse);
			cur = form ? form->As<RE::Actor>() : nullptr;
			if (usable(cur)) return cur;
			const bool held = cur && !cur->IsDead() && HeldByOwnerMod(cur);
			if (!form || held) {
				// not reachable right now (temporary ref in an unloaded cell, or switched off by its home mod): stays
				// main, another horse helps out once; without one the held horse itself is returned (Papyrus explains it)
				RE::Actor* sub = nullptr;
				for (auto& h : horses)
					if (auto a = ActorOf(h.ref); usable(a) && (!sub || h.level > Find(sub)->level)) sub = a;
				logger::info("main horse {:08X} is not reachable now ({}{}) - using {} once", mainHorse, why, held ? ", disabled by its home mod" : "",
					sub ? sub->GetDisplayFullName() : "none");
				return sub ? sub : (held ? cur : nullptr);
			}
		}
		// no main horse, not in the stable any more, no actor (other form) or dead: choose a new one
		const RE::FormID old = mainHorse;
		RE::Actor* pick = nullptr;
		const char* rule = "highest level";
		if (auto player = RE::PlayerCharacter::GetSingleton()) {
			auto last = player->GetInfoRuntimeData().lastRiddenMount.get();
			if (last && usable(last.get()) && Find(last.get())) { pick = last.get(); rule = "last ridden"; }
		}
		if (!pick) {
			const Horse* best = nullptr;
			for (auto& h : horses) {
				auto a = ActorOf(h.ref);
				if (!usable(a)) continue;
				if (!best || h.level > best->level || (h.level == best->level && h.xp > best->xp)) { best = &h; pick = a; }
			}
		}
		mainHorse = pick ? pick->GetFormID() : 0;
		if (pick && mainHorse != old) {
			auto h = Find(pick);
			logger::info("main horse: {} ({}) -> {} {:08X} level {} ({})", old ? std::format("{:08X} invalid", old) : std::string("none set"), why,
				pick->GetDisplayFullName(), mainHorse, h ? h->level : 0, rule);
		}
		return pick;
	}

	// XP for the next level: 100 at level 1 (about 140 m of riding) up to ~2 000 at level 49 (~2.9 km)
	float Stable::XPNeeded(std::int32_t level) { return 60.0f + 40.0f * static_cast<float>(level); }

	// one point per level, one bonus point every 5 levels: 59 points at level 50
	std::int32_t Stable::TotalPoints(std::int32_t level) { return (level - 1) + level / 5; }

	std::int32_t Stable::FreePoints(const Horse& h)
	{
		std::int32_t used = 0;
		for (auto p : h.points) used += p;
		return TotalPoints(h.level) - used;
	}

	bool Stable::Spend(Horse& h, int attr)
	{
		if (attr < 0 || attr >= kAttrCount || FreePoints(h) <= 0 || h.points[attr] >= kInfo[attr].maxPoints) return false;
		h.points[attr]++;
		Apply(h);
		return true;
	}

	void Stable::AddXP(Horse& h, float xp, bool notify)
	{
		if (h.level >= kMaxLevel || xp <= 0.0f) return;
		h.xp += xp * Settings::Get().xpMult;
		bool up = false;
		while (h.level < kMaxLevel && h.xp >= XPNeeded(h.level)) {
			h.xp -= XPNeeded(h.level);
			h.level++;
			up = true;
		}
		if (h.level >= kMaxLevel) h.xp = 0.0f;
		if (up && notify && Settings::Get().notifications) {
			if (auto a = ActorOf(h.ref))
				RE::DebugNotification(std::format("{} reached level {} - {} free point(s).", a->GetDisplayFullName(), h.level, FreePoints(h)).c_str());
		}
	}

	struct AVMap
	{
		int             attr;
		RE::ActorValue  av;
		float           perPoint;
	};
	static const AVMap kAV[] = {
		{ kSpeed, RE::ActorValue::kSpeedMult, 2.0f },
		{ kStamina, RE::ActorValue::kStamina, 10.0f },
		{ kRegen, RE::ActorValue::kStaminaRateMult, 10.0f },
		{ kHealth, RE::ActorValue::kHealth, 15.0f },
		{ kCourage, RE::ActorValue::kConfidence, 1.0f },
	};

	void Stable::Apply(Horse& h)
	{
		auto a = ActorOf(h.ref);
		if (!a) return;
		auto avo = a->AsActorValueOwner();
		bool speed = false;
		for (const auto& m : kAV) {
			float target = m.perPoint * static_cast<float>(h.points[m.attr]);
			float delta = target - h.applied[m.attr];
			if (std::abs(delta) > 0.001f) {
				BS::ModAV(avo, m.av, delta);
				h.applied[m.attr] = target;
				if (m.attr == kSpeed) speed = true;
			}
		}
		if (speed) {  // the engine only picks up a new speed after a carry weight change
			BS::ModAV(avo, RE::ActorValue::kCarryWeight, 0.1f);
			BS::ModAV(avo, RE::ActorValue::kCarryWeight, -0.1f);
		}
	}

	void Stable::ApplyAllLoaded()
	{
		for (auto& h : horses) Apply(h);
	}

	float Stable::BagCapacity(const Horse& h) { return 60.0f + 30.0f * static_cast<float>(h.points[kBags]); }

	std::string Stable::StatusText(const Horse& h)
	{
		auto a = ActorOf(h.ref);
		std::string s = std::format("{}{}\n\nLevel {} of {}", a ? a->GetDisplayFullName() : "Horse", h.ref == mainHorse ? " (main horse)" : "", h.level, kMaxLevel);
		if (h.level < kMaxLevel)
			s += std::format(" - next level {:.0f}%", 100.0f * h.xp / XPNeeded(h.level));
		if (FreePoints(h) > 0)
			s += std::format("\nFree points: {}\n", FreePoints(h));
		else
			s += std::format("\nNo free points - the next point comes with level {}.\n", h.level + 1);
		for (int i = 0; i < kAttrCount; ++i)
			s += std::format("\n{}: {}/{}", kInfo[i].name, h.points[i], kInfo[i].maxPoints);
		s += std::format("\n\nSaddlebags: {:.0f} carry weight", BagCapacity(h));
		return s;
	}

	// ---------------------------------------------------------------- co-save
	static constexpr std::uint32_t kVersion = 1;

	void Stable::Save(SKSE::SerializationInterface* s)
	{
		std::scoped_lock l(lock);
		if (!s->OpenRecord('STBL', kVersion)) return;
		std::uint32_t n = static_cast<std::uint32_t>(horses.size());
		s->WriteRecordData(mainHorse);
		s->WriteRecordData(n);
		for (const auto& h : horses) {
			s->WriteRecordData(h.ref);
			s->WriteRecordData(h.bag);
			s->WriteRecordData(h.level);
			s->WriteRecordData(h.xp);
			s->WriteRecordData(h.points.data(), sizeof(h.points));
			s->WriteRecordData(h.applied.data(), sizeof(h.applied));
			s->WriteRecordData(h.fedXP);
			s->WriteRecordData(h.fedDay);
		}
	}

	void Stable::Load(SKSE::SerializationInterface* s, std::uint32_t version, std::uint32_t)
	{
		std::scoped_lock l(lock);
		horses.clear();
		if (version != kVersion) return;
		RE::FormID mainRaw = 0;
		std::uint32_t n = 0;
		s->ReadRecordData(mainRaw);
		s->ReadRecordData(n);
		RE::FormID mainNew = 0;
		if (!s->ResolveFormID(mainRaw, mainNew)) mainNew = 0;
		mainHorse = mainNew;
		loadedRecord = true;
		for (std::uint32_t i = 0; i < n; ++i) {
			Horse h;
			s->ReadRecordData(h.ref);
			s->ReadRecordData(h.bag);
			s->ReadRecordData(h.level);
			s->ReadRecordData(h.xp);
			s->ReadRecordData(h.points.data(), sizeof(h.points));
			s->ReadRecordData(h.applied.data(), sizeof(h.applied));
			s->ReadRecordData(h.fedXP);
			s->ReadRecordData(h.fedDay);
			RE::FormID ref = 0, bag = 0;
			if (!s->ResolveFormID(h.ref, ref)) continue;  // horse no longer exists (plugin removed)
			h.ref = ref;
			h.bag = s->ResolveFormID(h.bag, bag) ? bag : 0;
			horses.push_back(h);
		}
		logger::info("stable loaded: {} horse(s)", horses.size());
	}

	void Stable::Revert()
	{
		std::scoped_lock l(lock);
		horses.clear();
		mainHorse = 0;
		loadedRecord = false;
	}

	// runde4b (user decision 11.12.): ImportOwned (every PlayerFaction / player owned horse joined on its own: after
	// loading a save without stable data, menu button, Papyrus ImportOwnedHorses) is removed completely. Horses only join
	// when the player adds them (Add). PruneUnavailable stays: it removes such unused auto-imported entries again.
}
