// Papyrus natives (script "BondedSteeds") used by the Call Horse power and the horse menu.
#include "papyrus.h"
#include "settings.h"
#include "stable.h"
#include "tracker.h"
#include "ui.h"
#include "companion.h"
#include <numbers>
#include <set>

namespace BS::Papyrus
{
	using VM = RE::BSScript::IVirtualMachine;
	using Tag = RE::StaticFunctionTag;

	static Stable& S() { return Stable::Get(); }

	bool AddHorse(Tag*, RE::Actor* a)
	{
		// the player's own choice (hold Activate at a horse / Call Horse on its back -> Take into your stable)
		if (!a || a->IsDead() || !IsRideable(a) || BelongsToOther(a)) return false;
		std::scoped_lock l(S().lock);
		bool ok = S().Add(a);
		if (ok) {
			if (auto h = S().Find(a)) S().Apply(*h);
		}
		return ok;
	}
	// runde4b (user decision 11.12.): automatic registration by other scripts (Star Unicorns on purchase and its 5 s
	// "join all" check) no longer adds anything - horses join only when the player adds them. Kept as a function so old
	// callers do not log Papyrus errors; returns whether the horse is already in the stable. Logged once per horse.
	bool RegisterHorse(Tag*, RE::Actor* a)
	{
		static std::set<RE::FormID> logged;
		std::scoped_lock l(S().lock);
		if (!a) return false;
		bool in = S().Find(a) != nullptr;
		if (!in && logged.insert(a->GetFormID()).second)
			logger::info("RegisterHorse({} {:08X}) from another script ignored - horses join only when the player adds them", a->GetDisplayFullName(), a->GetFormID());
		return in;
	}
	bool RemoveHorse(Tag*, RE::Actor* a) { std::scoped_lock l(S().lock); return S().Remove(a); }
	bool IsRegistered(Tag*, RE::Actor* a) { std::scoped_lock l(S().lock); return S().Find(a) != nullptr; }
	// used by Call Horse (direct call without the menu): always a stable horse, never a new one
	RE::Actor* GetMainHorse(Tag*)
	{
		std::scoped_lock l(S().lock);
		auto a = S().ResolveMain("call");
		auto h = a ? S().Find(a) : nullptr;
		if (a)
			logger::info("Call Horse: main horse {} {:08X} level {}{}{}", a->GetDisplayFullName(), a->GetFormID(), h ? h->level : 0,
				a->Is3DLoaded() ? "" : ", not loaded", a->IsDisabled() ? ", disabled" : "");
		else
			logger::info("Call Horse: no horse in the stable ({} entries)", S().horses.size());
		return a;
	}
	void SetMainHorse(Tag*, RE::Actor* a)
	{
		std::scoped_lock l(S().lock);
		if (S().Find(a)) {
			S().mainHorse = a->GetFormID();
			if (Settings::Get().notifications) RE::DebugNotification(std::format("{} is now your main horse.", a->GetDisplayFullName()).c_str());
		}
	}
	std::int32_t GetHorseCount(Tag*) { std::scoped_lock l(S().lock); return static_cast<std::int32_t>(S().horses.size()); }
	RE::Actor* GetHorse(Tag*, std::int32_t i)
	{
		std::scoped_lock l(S().lock);
		return (i >= 0 && i < static_cast<std::int32_t>(S().horses.size())) ? ActorOf(S().horses[i].ref) : nullptr;
	}

	// the registered horse closest to the player within the radius (loaded horses only)
	RE::Actor* FindNearbyHorse(Tag*, float radius)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		std::scoped_lock l(S().lock);
		RE::Actor* best = nullptr;
		float bestD = radius;
		for (auto& h : S().horses) {
			auto a = ActorOf(h.ref);
			if (!a || !a->Is3DLoaded() || a->GetParentCell() != player->GetParentCell() && !(a->GetParentCell() && a->GetParentCell()->IsExteriorCell() && player->GetParentCell() && player->GetParentCell()->IsExteriorCell())) continue;
			float d = a->GetPosition().GetDistance(player->GetPosition());
			if (d < bestD) { bestD = d; best = a; }
		}
		return best;
	}

	RE::BSFixedString GetStatusText(Tag*, RE::Actor* a)
	{
		std::scoped_lock l(S().lock);
		auto h = S().Find(a);
		return h ? S().StatusText(*h).c_str() : "";
	}
	std::int32_t GetLevel(Tag*, RE::Actor* a) { std::scoped_lock l(S().lock); auto h = S().Find(a); return h ? h->level : 0; }
	std::int32_t GetFreePoints(Tag*, RE::Actor* a) { std::scoped_lock l(S().lock); auto h = S().Find(a); return h ? Stable::FreePoints(*h) : 0; }
	bool SpendPoint(Tag*, RE::Actor* a, std::int32_t attr) { std::scoped_lock l(S().lock); auto h = S().Find(a); return h && S().Spend(*h, attr); }
	RE::TESObjectREFR* GetSaddlebag(Tag*, RE::Actor* a)
	{
		std::scoped_lock l(S().lock);
		auto h = S().Find(a);
		return h && h->bag ? RE::TESForm::LookupByID<RE::TESObjectREFR>(h->bag) : nullptr;
	}
	void SetSaddlebag(Tag*, RE::Actor* a, RE::TESObjectREFR* bag)
	{
		std::scoped_lock l(S().lock);
		if (auto h = S().Find(a); h && bag) h->bag = bag->GetFormID();
	}
	float GetSaddlebagCapacity(Tag*, RE::Actor* a) { std::scoped_lock l(S().lock); auto h = S().Find(a); return h ? Stable::BagCapacity(*h) : 0.0f; }
	RE::BSFixedString FeedHorse(Tag*, RE::Actor* a) { return Feed(a).c_str(); }
	bool RenameHorse(Tag*, RE::Actor* a, RE::BSFixedString name)
	{
		if (!a || name.empty()) return false;
		{
			std::scoped_lock l(S().lock);
			if (!S().Find(a)) return false;
		}
		return a->SetDisplayName(name, true);
	}
	bool IsFollowing(Tag*, RE::Actor* a) { return Companion::IsFollowing(a); }
	bool CallMenuEnabled(Tag*) { return Settings::Get().callMenu; }
	bool OpenStableMenu(Tag*) { return UI::Open(); }
	bool OpenStableMenuFor(Tag*, RE::Actor* a) { return UI::OpenFor(a); }
	bool OpenSkillsMenu(Tag*, RE::Actor* a) { return UI::OpenSkills(a); }
	void RefreshStableMenu(Tag*) { UI::Refresh(); }
	void AddXP(Tag*, RE::Actor* a, float xp) { std::scoped_lock l(S().lock); if (auto h = S().Find(a)) S().AddXP(*h, xp, true); }

	// runde4: the horse is switched off by its home mod (enable parent, e.g. not bought there yet) - it can not be called
	bool IsHeldByOwnerMod(Tag*, RE::Actor* a) { return HeldByOwnerMod(a); }

	// runde4 Call Horse for far away / unloaded horses (like Convenient Horses): a spot out of sight behind the player
	// (away from the camera; first person: behind the player's back), 900 / 650 / 400 units away, turned up to 60 degrees
	// to the side if needed. Only spots with known ground close to the player's height and not deep under water.
	// Returns the offset [x, y, z] relative to the player for MoveTo, empty if there is no good spot (Papyrus then uses
	// 300 units behind the player as before).
	std::vector<float> CallSpot(Tag*)
	{
		std::vector<float> out;
		auto player = RE::PlayerCharacter::GetSingleton();
		auto cell = player ? player->GetParentCell() : nullptr;
		auto tes = RE::TES::GetSingleton();
		if (!player || !cell || !cell->IsExteriorCell() || !tes) return out;
		const auto p = player->GetPosition();
		float dir = player->GetAngleZ() + std::numbers::pi_v<float>;  // behind the player (heading: 0 = +y, clockwise)
		if (auto cam = RE::PlayerCamera::GetSingleton(); cam && cam->cameraRoot) {
			const auto c = cam->cameraRoot->world.translate;
			const float dx = c.x - p.x, dy = c.y - p.y;
			if (dx * dx + dy * dy > 60.0f * 60.0f) dir = std::atan2(dx, dy);  // third person: on the camera's side, beyond it
		}
		float water = -1.0e9f;
		cell->GetWaterHeight(p, water);
		for (float dist : { 900.0f, 650.0f, 400.0f }) {
			for (float turnDeg : { 0.0f, 30.0f, -30.0f, 60.0f, -60.0f }) {
				const float a = dir + turnDeg * std::numbers::pi_v<float> / 180.0f;
				RE::NiPoint3 s{ p.x + std::sin(a) * dist, p.y + std::cos(a) * dist, p.z };
				float land = 0.0f;
				if (!tes->GetLandHeight(s, land)) continue;
				if (land > p.z + 250.0f || land < p.z - 300.0f) continue;  // cliff / gorge between
				if (water > -1.0e8f && land < water - 60.0f) continue;     // deep water
				s.z = land + 30.0f;
				out = { s.x - p.x, s.y - p.y, s.z - p.z };
				logger::info("Call Horse: spot {:.0f} units away, turned {:.0f} deg, height {:+.0f}", dist, turnDeg, s.z - p.z);
				return out;
			}
		}
		logger::info("Call Horse: no free spot out of sight - the horse appears 300 units behind the player");
		return out;
	}

	bool Register(VM* vm)
	{
		constexpr auto C = "BondedSteeds"sv;
		vm->RegisterFunction("AddHorse"sv, C, AddHorse);
		vm->RegisterFunction("IsHeldByOwnerMod"sv, C, IsHeldByOwnerMod);
		vm->RegisterFunction("CallSpot"sv, C, CallSpot);
		vm->RegisterFunction("RegisterHorse"sv, C, RegisterHorse);
		vm->RegisterFunction("RemoveHorse"sv, C, RemoveHorse);
		vm->RegisterFunction("IsRegistered"sv, C, IsRegistered);
		vm->RegisterFunction("GetMainHorse"sv, C, GetMainHorse);
		vm->RegisterFunction("SetMainHorse"sv, C, SetMainHorse);
		vm->RegisterFunction("GetHorseCount"sv, C, GetHorseCount);
		vm->RegisterFunction("GetHorse"sv, C, GetHorse);
		vm->RegisterFunction("FindNearbyHorse"sv, C, FindNearbyHorse);
		vm->RegisterFunction("GetStatusText"sv, C, GetStatusText);
		vm->RegisterFunction("GetLevel"sv, C, GetLevel);
		vm->RegisterFunction("GetFreePoints"sv, C, GetFreePoints);
		vm->RegisterFunction("SpendPoint"sv, C, SpendPoint);
		vm->RegisterFunction("GetSaddlebag"sv, C, GetSaddlebag);
		vm->RegisterFunction("SetSaddlebag"sv, C, SetSaddlebag);
		vm->RegisterFunction("GetSaddlebagCapacity"sv, C, GetSaddlebagCapacity);
		vm->RegisterFunction("FeedHorse"sv, C, FeedHorse);
		vm->RegisterFunction("CallMenuEnabled"sv, C, CallMenuEnabled);
		vm->RegisterFunction("AddXP"sv, C, AddXP);
		vm->RegisterFunction("RenameHorse"sv, C, RenameHorse);
		vm->RegisterFunction("IsFollowing"sv, C, IsFollowing);
		vm->RegisterFunction("OpenStableMenu"sv, C, OpenStableMenu);
		vm->RegisterFunction("OpenStableMenuFor"sv, C, OpenStableMenuFor);
		vm->RegisterFunction("OpenSkillsMenu"sv, C, OpenSkillsMenu);
		vm->RegisterFunction("RefreshStableMenu"sv, C, RefreshStableMenu);
		return true;
	}
}
