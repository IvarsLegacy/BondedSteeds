#include "saddle.h"
#include "perf.h"
#include "settings.h"
#include "stable.h"
#include "ui.h"

#include <functional>
#include <thread>

namespace BS::Saddle
{
	enum class Kind { kNone, kUse, kTalk };

	static Kind Classify(RE::TESObjectREFR* r, RE::Actor* player, RE::Actor* mount)
	{
		if (!r || r == player || r == mount || r->IsDisabled() || r->IsDeleted() || !r->Is3DLoaded()) return Kind::kNone;
		const auto& cfg = Settings::Get();
		if (auto a = r->As<RE::Actor>()) {
			if (a->IsDead()) return cfg.saddleLoot ? Kind::kUse : Kind::kNone;  // search the body
			if (!cfg.saddleTalk || a->IsHostileToActor(player) || a->IsInCombat() || a->IsAMount()) return Kind::kNone;
			return Kind::kTalk;
		}
		if (!cfg.saddleLoot) return Kind::kNone;
		auto base = r->GetBaseObject();
		if (!base) return Kind::kNone;
		switch (base->GetFormType()) {
		case RE::FormType::Flora:
		case RE::FormType::Tree:
		case RE::FormType::Ingredient:
		case RE::FormType::Misc:
		case RE::FormType::Weapon:
		case RE::FormType::Armor:
		case RE::FormType::Book:
		case RE::FormType::Ammo:
		case RE::FormType::AlchemyItem:
		case RE::FormType::Scroll:
		case RE::FormType::SoulGem:
		case RE::FormType::KeyMaster:
		case RE::FormType::Light:
		case RE::FormType::Container:
			return Kind::kUse;
		default:
			return Kind::kNone;
		}
	}

	// the closest usable thing in front of the horse (within reach of the saddle); what the crosshair points at counts
	// as a little closer. Harvested plants are skipped.
	static RE::TESObjectREFR* FindTarget(RE::PlayerCharacter* player, RE::Actor* mount, Kind& kind)
	{
		Perf::Scope perf("saddle.findTarget");  // once per Activate press on horseback
		RE::TESObjectREFR* aimed = nullptr;
		if (auto pick = RE::CrosshairPickData::GetSingleton()) aimed = pick->target.get().get();
		auto pos = player->GetPosition();
		float h = mount->GetAngleZ();
		float fx = std::sin(h), fy = std::cos(h);
		RE::TESObjectREFR* best = nullptr;
		float bestScore = 1e9f;
		auto consider = [&](RE::TESObjectREFR* r, bool ahead) {
			Kind k = Classify(r, player, mount);
			if (k == Kind::kNone) return;
			if (r->formFlags & RE::TESObjectREFR::RecordFlags::kHarvested) return;
			auto p = r->GetPosition();
			float dx = p.x - pos.x, dy = p.y - pos.y, d = std::hypot(dx, dy);
			if (std::abs(p.z - pos.z) > 260.0f) return;
			if (ahead && d > 1.0f && (dx * fx + dy * fy) / d < 0.5f) return;  // within ~60 deg ahead of the horse
			float score = d - (r == aimed ? 80.0f : 0.0f);
			if (score < bestScore) { bestScore = score; best = r; kind = k; }
		};
		if (aimed && aimed->GetPosition().GetDistance(pos) < 400.0f) consider(aimed, false);
		RE::TES::GetSingleton()->ForEachReferenceInRange(player, 330.0f, [&](RE::TESObjectREFR* r) {
			if (r && r != aimed) consider(r, true);
			return RE::BSContainer::ForEachResult::kContinue;
		});
		return best;
	}

	// ------------------------------------------------------------------------------------------------------------
	// The Activate button (A / E):
	//   on horseback   tap        use the target in front of the horse (harvest, pick up, loot, talk), else dismount
	//                  hold 0.5 s normal dismount
	//                  double-tap jump off backwards (QuickDismount)
	//   on foot, aiming at your horse   tap = mount, hold 0.5 s = small menu (Follow me / Wait here / Saddlebags / Feed)
	//   on foot, aiming at nothing      double-tap = mount your horse close by (QuickMount, optional)
	// Everything else goes to the game unchanged. With QuickDismount on, a single tap on horseback waits for the
	// double-tap window (0.3 s) before it acts.
	using Clock = std::chrono::steady_clock;

	static void PapyrusCall(const char* fn, RE::Actor* horse)
	{
		auto vm = BS::PapyrusVM();
		if (!vm) return;
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		if (horse) {
			auto args = RE::MakeFunctionArguments(static_cast<RE::Actor*>(horse));
			vm->DispatchStaticCall("BS_Actions"sv, fn, args, cb);
		} else {
			auto args = RE::MakeFunctionArguments();
			vm->DispatchStaticCall("BS_Actions"sv, fn, args, cb);
		}
	}

	static void Later(int ms, std::function<void()> fn)
	{
		std::thread([ms, fn = std::move(fn)] {
			std::this_thread::sleep_for(std::chrono::milliseconds(ms));
			SKSE::GetTaskInterface()->AddTask(fn);
		}).detach();
	}

	// own horse = in the stable. 11.12. runde4b (user decision): no horse ever joins on its own any more - owned horses
	// that are not in the stable are "foreign" here; holding Activate at them offers "Take into your stable".
	static RE::Actor* OwnHorse(RE::TESObjectREFR* r)
	{
		Perf::Scope perf("saddle.ownHorse");
		auto a = r ? r->As<RE::Actor>() : nullptr;
		if (!a || a->IsDead() || !a->Is3DLoaded()) return nullptr;
		auto& st = Stable::Get();
		std::scoped_lock l(st.lock);
		return st.Find(a) ? a : nullptr;
	}

	// quick mount: the last ridden horse of the stable, else the closest one, within a few steps
	static RE::Actor* HorseNearby(RE::PlayerCharacter* player)
	{
		constexpr float kRange = 400.0f;
		auto ok = [&](RE::Actor* a) {
			if (!a || a->IsDead() || !a->Is3DLoaded() || a->GetParentCell() != player->GetParentCell() && !(a->GetParentCell() && a->GetParentCell()->IsExteriorCell() && player->GetParentCell() && player->GetParentCell()->IsExteriorCell()))
				return false;
			RE::NiPointer<RE::Actor> rider;
			if (a->GetMountedBy(rider) && rider) return false;
			return a->GetPosition().GetDistance(player->GetPosition()) < kRange;
		};
		auto last = player->GetInfoRuntimeData().lastRiddenMount.get();
		if (last && ok(last.get()) && OwnHorse(last.get())) return last.get();
		auto& st = Stable::Get();
		std::scoped_lock l(st.lock);
		RE::Actor* best = nullptr;
		float bestD = kRange;
		for (auto& h : st.horses) {
			auto a = ActorOf(h.ref);
			if (!ok(a)) continue;
			float d = a->GetPosition().GetDistance(player->GetPosition());
			if (d < bestD) { bestD = d; best = a; }
		}
		return best;
	}

	// Jump off backwards, CH style (chstyle, 10.12.): the whole sequence runs in Papyrus BS_Actions.QuickDismountPlayer,
	// 1:1 after Convenient Horses 7.0 (Dismount, JumpStandingStart, TranslateTo 450 u/s behind the horse, JumpLandEnd
	// after 1.36 s). No position manipulation here; 1.6 s later one log line where the player landed.
	static void LogLanding(RE::ActorHandle horseHandle, float heading)
	{
		auto p = RE::PlayerCharacter::GetSingleton();
		auto horse = horseHandle.get();
		if (!p || !horse) return;
		RE::NiPointer<RE::Actor> m;
		const bool riding = p->GetMount(m) && m;
		const auto pp = p->GetPosition(), hp = horse->GetPosition();
		const float dx = pp.x - hp.x, dy = pp.y - hp.y;
		const float along = dx * std::sin(heading) + dy * std::cos(heading);
		const float side = dx * std::cos(heading) - dy * std::sin(heading);
		logger::info("quick dismount: result - {}{:.0f} units from the horse, {:.0f} along (negative = behind), {:.0f} sideways, {:.0f} height",
			riding ? "STILL RIDING, " : "", std::hypot(dx, dy), along, side, pp.z - hp.z);
	}

	static void JumpOff()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		RE::NiPointer<RE::Actor> mount;
		if (!player || !player->GetMount(mount) || !mount) return;
		logger::info("quick dismount: start - CH-style jump off (Papyrus QuickDismountPlayer)");
		PapyrusCall("QuickDismountPlayer", mount.get());
		Later(1600, [h = mount->GetHandle(), hd = mount->GetAngleZ()] { LogLanding(h, hd); });
		// 1.0.3 (player report: "dismounting quickly while holding a weapon leaves me stuck on the horse"): reproduced
		// 25.12. at a gallop / with a bow - the engine sometimes does not take the rider off, and the jump animation
		// (JumpStandingStart, CH) then leaves him in the saddle in the jump state, unable to move; Dismount() no longer
		// works then. If he still sits on the horse 2.5 s later, the engine takes him off at once and the jump ends.
		Later(2500, [] {
			auto p = RE::PlayerCharacter::GetSingleton();
			RE::NiPointer<RE::Actor> m;
			if (!p || !p->GetMount(m) || !m) return;
			bool jump = false;
			p->GetGraphVariableBool("bInJumpState", jump);
			logger::info("quick dismount: rescue - still on the horse after 2.5 s (jump state {}), taking the player off", jump);
			p->StopInteractingQuick(false);
			Later(300, [] {
				auto p = RE::PlayerCharacter::GetSingleton();
				if (!p) return;
				p->NotifyAnimationGraph("MountedSwimStop");  // the fast-sheathe state of the jump, if it is still on
				bool jump = false;
				if (p->GetGraphVariableBool("bInJumpState", jump) && jump) p->NotifyAnimationGraph("JumpLandEnd");
				RE::NiPointer<RE::Actor> m;
				const bool riding = p && p->GetMount(m) && m;
				logger::info("quick dismount: rescue - {}", riding ? "STILL RIDING" : "player is off the horse");
			});
		});
	}

#if 0  // previous own implementations (slide per frame) - replaced by the CH-style sequence above
	// Jump off backwards (own implementation).
	// History (10.12.): setting the player behind the horse once, 120 ms after StopInteractingQuick, was overwritten by
	// the running dismount (the engine keeps snapping the rider to the horse's dismount point until the riding state is
	// over). Fix b waited until the dismount was completely over (~250 ms) and then teleported him 170 units behind the
	// horse - it worked, but the user saw a stall and then a snap.
	// Now (dismount2): StopInteractingQuick takes the rider off and, from the first frame he is out of the saddle, a
	// per-frame driver (PlayerCharacter::Update hook, after the engine's own update, so our position is the last word in
	// that frame) slides him from where he is to the spot behind the horse over 0.25 s (ease-out with a small hop). After
	// the 0.25 s he is held on that spot until the dismount is completely over (3 frames in a row), then released.
	// 0.3 s later one safety check: only if he really ended up too close to / not behind the horse he is moved there
	// (engine MoveTo). If the quick path does not dismount within 0.3 s, the normal dismount is used and the slide starts
	// as soon as that one takes him out of the saddle. Per-frame work happens only while a jump-off runs.
	static bool BehindSpot(RE::Actor* horse, float heading, float dist, RE::NiPoint3& out)
	{
		const auto hp = horse->GetPosition();
		out = { hp.x - std::sin(heading) * dist, hp.y - std::cos(heading) * dist, hp.z };
		float land = 0.0f;
		auto cell = horse->GetParentCell();
		if (cell && cell->IsExteriorCell() && RE::TES::GetSingleton()->GetLandHeight(out, land)) {
			if (land > hp.z + 90.0f || land < hp.z - 250.0f) return false;  // hillside / drop behind the horse
			if (land > out.z - 40.0f) out.z = land;                        // on (bridges: above) the ground
		}
		out.z += 30.0f;
		return true;
	}

	// completely on foot: no mount, not riding, sit state normal, riding behaviour graph left
	static bool FullyOff(RE::PlayerCharacter* p)
	{
		RE::NiPointer<RE::Actor> m;
		if (p->GetMount(m) && m) return false;
		if (p->IsOnMount()) return false;
		if (p->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) return false;
		bool riding = false;
		if (p->GetGraphVariableBool("bIsRiding", riding) && riding) return false;
		return true;
	}

	// horse-relative position of the player: distance (horizontal), along the heading (negative = behind), sideways
	static void Relative(RE::PlayerCharacter* p, RE::Actor* horse, float heading, float& dist, float& along, float& side)
	{
		const auto pp = p->GetPosition(), hp = horse->GetPosition();
		const float dx = pp.x - hp.x, dy = pp.y - hp.y;
		dist = std::hypot(dx, dy);
		along = dx * std::sin(heading) + dy * std::cos(heading);
		side = dx * std::cos(heading) - dy * std::sin(heading);
	}

	static bool BadSpot(RE::PlayerCharacter* p, RE::Actor* horse, float heading)
	{
		float d, along, side;
		Relative(p, horse, heading, d, along, side);
		return d < 120.0f || along > -60.0f;  // too close (inside / on top) or not behind the horse
	}

	static void MoveBehind(RE::PlayerCharacter* p, RE::Actor* horse, const RE::NiPoint3& spot, bool engineMove)
	{
		if (engineMove) {
			// TESObjectREFR::MoveTo_Impl (engine side of Papyrus MoveTo; private in CommonLib, so called directly)
			using func_t = void(RE::TESObjectREFR*, const RE::ObjectRefHandle&, RE::TESObjectCELL*, RE::TESWorldSpace*, const RE::NiPoint3&, const RE::NiPoint3&);
			static REL::Relocation<func_t> moveTo{ RELOCATION_ID(56227, 56626) };
			RE::NiPoint3 rot{ 0.0f, 0.0f, p->GetAngleZ() };
			moveTo(p, horse->CreateRefHandle(), p->GetParentCell(), p->GetWorldspace(), spot, rot);
		} else {
			p->SetPosition(spot, true);
		}
	}

	// ---- per-frame jump-off driver (game thread only) ----
	struct JumpState
	{
		bool              active{ false };
		bool              off{ false };        // out of the saddle, slide running
		bool              fallback{ false };   // normal dismount had to be used
		RE::ActorHandle   horse;
		float             heading{ 0.0f };
		float             dist{ 170.0f };
		RE::NiPoint3      start{};
		RE::NiPoint3      target{};
		int               offFrames{ 0 };
		Clock::time_point t0{};
		Clock::time_point tOff{};
	};
	static JumpState g_jump;
	static constexpr float kSlideSeconds = 0.25f;

	static float Seconds(Clock::time_point from) { return std::chrono::duration<float>(Clock::now() - from).count(); }

	// 0.3 s after the release: one safety check and the single result line
	static void FinalCheck(RE::ActorHandle horseHandle, float heading, float dist, int ms, bool fallback)
	{
		auto p = RE::PlayerCharacter::GetSingleton();
		auto horse = horseHandle.get();
		if (!p || !horse) return;
		if (!FullyOff(p)) { logger::info("quick dismount: result - player is riding again, no check"); return; }
		float d, along, side;
		Relative(p, horse.get(), heading, d, along, side);
		const float dz = p->GetPositionZ() - horse->GetPositionZ();
		std::string fix;
		if (BadSpot(p, horse.get(), heading)) {
			RE::NiPoint3 spot;
			if (BehindSpot(horse.get(), heading, dist, spot) || BehindSpot(horse.get(), heading, 135.0f, spot)) {
				MoveBehind(p, horse.get(), spot, true);
				fix = " - bad spot, corrected (moved behind the horse)";
			} else {
				fix = " - NOT behind the horse, no free spot to correct";
			}
		}
		logger::info("quick dismount: result - landed {:.0f} units from the horse, {:.0f} along (negative = behind), {:.0f} sideways, {:.0f} height, slide done after {} ms{}{}",
			d, along, side, dz, ms, fallback ? " (normal dismount)" : "", fix.empty() ? " - ok, no correction" : fix);
	}

	static void FinishJump(RE::PlayerCharacter* p)
	{
		g_jump.active = false;
		if (auto cc = p->GetCharController())  // no leftover speed from the slide / hold
			cc->SetLinearVelocityImpl(RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f));
		const int ms = static_cast<int>(Seconds(g_jump.t0) * 1000.0f);
		Later(300, [h = g_jump.horse, hd = g_jump.heading, d = g_jump.dist, ms, fb = g_jump.fallback] { FinalCheck(h, hd, d, ms, fb); });
	}

	static void JumpTick()
	{
		auto p = RE::PlayerCharacter::GetSingleton();
		auto horse = g_jump.horse.get();
		if (!p || !horse || p->IsDead()) { g_jump.active = false; return; }
		const float total = Seconds(g_jump.t0);
		if (!g_jump.off) {
			RE::NiPointer<RE::Actor> m;
			if (p->GetMount(m) && m) {  // still in the saddle
				if (!g_jump.fallback && total > 0.3f) {
					g_jump.fallback = true;
					PapyrusCall("DismountPlayer", nullptr);
				}
				if (total > 4.0f) {
					g_jump.active = false;
					logger::info("quick dismount: result - player did not leave the saddle in 4 s, not moved");
				}
				return;
			}
			g_jump.off = true;
			g_jump.tOff = Clock::now();
			g_jump.start = p->GetPosition();
		}
		const float t = (std::min)(Seconds(g_jump.tOff) / kSlideSeconds, 1.0f);
		RE::NiPoint3 spot;
		if (BehindSpot(horse.get(), g_jump.heading, g_jump.dist, spot)) {  // follows a horse that still moves
			spot.z -= 20.0f;                                                 // land ~10 units above the ground
			g_jump.target = spot;
		}
		const float e = 1.0f - (1.0f - t) * (1.0f - t);  // ease-out: quick push off, soft landing
		RE::NiPoint3 pos = g_jump.start + (g_jump.target - g_jump.start) * e;
		pos.z += 35.0f * std::sin(t * 3.14159265f);       // small hop
		p->SetPosition(pos, true);
		if (t < 1.0f) return;
		g_jump.offFrames = FullyOff(p) ? g_jump.offFrames + 1 : 0;
		if (g_jump.offFrames >= 3 || total > 4.0f) FinishJump(p);
	}

	struct PlayerUpdateHook
	{
		static void Update(RE::PlayerCharacter* self, float delta)
		{
			original(self, delta);
			if (g_jump.active) JumpTick();
		}
		static inline REL::Relocation<decltype(Update)> original;
	};

	static void JumpOff()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		RE::NiPointer<RE::Actor> mount;
		if (g_jump.active || !player || !player->GetMount(mount) || !mount) return;
		const float heading = mount->GetAngleZ();
		RE::NiPoint3 spot;
		float dist = 170.0f;
		bool ok = BehindSpot(mount.get(), heading, dist, spot);
		if (!ok) { dist = 135.0f; ok = BehindSpot(mount.get(), heading, dist, spot); }
		player->StopInteractingQuick(false);
		if (!ok) {
			logger::info("quick dismount: start - no free spot behind the horse (slope), normal quick dismount without slide");
			return;
		}
		spot.z -= 20.0f;
		g_jump = {};
		g_jump.active = true;
		g_jump.horse = mount->GetHandle();
		g_jump.heading = heading;
		g_jump.dist = dist;
		g_jump.target = spot;
		g_jump.t0 = Clock::now();
		logger::info("quick dismount: start - sliding the player {:.0f} units behind the horse over {:.2f} s", dist, kSlideSeconds);
	}
#endif

	struct ActivateHook
	{
		enum class State { kIdle, kMountedPress, kMountedWait, kSwallow, kHorsePress };

		static inline REL::Relocation<decltype(&RE::ActivateHandler::ProcessButton)> original;
		static inline State state = State::kIdle;
		static inline bool held = false;                 // the hold action of this press already ran
		static inline RE::ObjectRefHandle target;        // saddle target of this press (may be empty)
		static inline RE::ActorHandle horse;             // horse aimed at (on foot)
		static inline bool foreign = false;              // ... and it is not in the stable
		static inline std::uint32_t seq = 0;             // double-tap window id
		static inline Clock::time_point lastEmptyTap{};  // last press on foot with nothing aimed at
		static inline Clock::time_point quietUntil{};    // presses right after mounting are ignored

		static inline Kind targetKind = Kind::kNone;    // kind of the saddle target of this press
		static inline Clock::time_point talkUntil{};     // 1.0.2: one saddle conversation at a time

		static void Use(RE::ObjectRefHandle handle, Kind kind)
		{
			if (kind == Kind::kTalk) {
				// 1.0.2 (crash report 24.12.): no engine ActivateRef on a person while everybody still moves - the
				// conversation runs in Papyrus the Convenient Horses way (BS_Actions.SaddleTalk: hold still, wait, Activate)
				const auto now = Clock::now();
				if (now < talkUntil) return;
				talkUntil = now + std::chrono::seconds(3);
				SKSE::GetTaskInterface()->AddTask([handle] {
					auto r = handle.get();
					auto a = r ? r->As<RE::Actor>() : nullptr;
					if (!a || a->IsDead()) return;
					RE::NiPointer<RE::Actor> mount;
					RE::Actor* m = a->GetMount(mount) && mount ? mount.get() : nullptr;
					auto vm = BS::PapyrusVM();
					if (!vm) return;
					RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
					auto args = RE::MakeFunctionArguments(static_cast<RE::Actor*>(a), static_cast<RE::Actor*>(m));
					vm->DispatchStaticCall("BS_Actions"sv, "SaddleTalk"sv, args, cb);
					logger::info("saddle: talk to {} [{:08X}] (Papyrus SaddleTalk){}", a->GetDisplayFullName(), a->GetFormID(), m ? ", it rides" : "");
				});
				return;
			}
			SKSE::GetTaskInterface()->AddTask([handle] {
				auto p = RE::PlayerCharacter::GetSingleton();
				if (auto r = handle.get(); r && p) r->ActivateRef(p, 0, nullptr, 1, false);
			});
		}

		static void Mount(RE::ActorHandle h)
		{
			quietUntil = Clock::now() + std::chrono::milliseconds(1500);
			SKSE::GetTaskInterface()->AddTask([h] {
				auto p = RE::PlayerCharacter::GetSingleton();
				if (auto a = h.get(); a && p) a->ActivateRef(p, 0, nullptr, 1, false);
			});
		}

		// Activate held 0.5 s at a horse (on foot): stable horse -> small menu; other horse -> hint (runs from a timer, so
		// it does not depend on the game sending "held" repeats for the button)
		static void HorseHold()
		{
			held = true;
			RE::ActorHandle h = horse;
			bool f = foreign;
			SKSE::GetTaskInterface()->AddTask([h, f] {
				auto a = h.get();
				if (!a) return;
				// runde4b: a horse that is not in the stable is only ever taken in by the player's own choice
				PapyrusCall(f ? "OfferStable" : "HoldMenu", a.get());
			});
		}

		// the single tap on horseback: use the target, without one dismount as the game does
		static void SingleTap(RE::ObjectRefHandle t, Kind kind)
		{
			if (t) Use(t, kind);
			else SKSE::GetTaskInterface()->AddTask([] { PapyrusCall("DismountPlayer", nullptr); });
		}

		static void Mounted(RE::ActivateHandler* self, RE::ButtonEvent* e, RE::PlayerControlsData* data, RE::PlayerCharacter* player, RE::Actor* mount)
		{
			const auto& cfg = Settings::Get();
			if (e->IsDown()) {
				if (Clock::now() < quietUntil) { state = State::kSwallow; return; }
				if (state == State::kMountedWait && cfg.quickDismount) {  // second tap: jump off
					++seq;
					state = State::kSwallow;
					// 1.0.3: no further Activate presses while the jump runs (CH: GoToState("Busy")) - a third tap used to
					// start a normal dismount in the middle of the jump
					quietUntil = Clock::now() + std::chrono::milliseconds(1800);
					SKSE::GetTaskInterface()->AddTask(JumpOff);
					return;
				}
				held = false;
				Kind kind = Kind::kNone;
				auto t = FindTarget(player, mount, kind);
				target = t ? t->GetHandle() : RE::ObjectRefHandle{};
				targetKind = t ? kind : Kind::kNone;
				if (!t && !cfg.quickDismount) { state = State::kIdle; original(self, e, data); return; }
				state = State::kMountedPress;
				std::uint32_t id = ++seq;
				Later(500, [id] {
					if (seq != id || state != State::kMountedPress || held) return;
					held = true;
					PapyrusCall("DismountPlayer", nullptr);
				});
				return;
			}
			if (state == State::kMountedPress) {
				if (e->IsHeld() && !held && e->HeldDuration() >= 0.5f) {
					held = true;
					SKSE::GetTaskInterface()->AddTask([] { PapyrusCall("DismountPlayer", nullptr); });
				} else if (e->IsUp()) {
					if (held) { state = State::kIdle; return; }
					if (!cfg.quickDismount) { state = State::kIdle; SingleTap(target, targetKind); return; }
					state = State::kMountedWait;
					std::uint32_t id = ++seq;
					RE::ObjectRefHandle t = target;
					Kind k = targetKind;
					Later(300, [id, t, k] {
						if (seq != id || state != State::kMountedWait) return;
						state = State::kIdle;
						auto p = RE::PlayerCharacter::GetSingleton();
						RE::NiPointer<RE::Actor> m;
						if (p && p->GetMount(m) && m) SingleTap(t, k);
					});
				}
				return;
			}
			if (state == State::kSwallow) {
				if (e->IsUp()) state = State::kIdle;
				return;
			}
			original(self, e, data);
		}

		static void OnFoot(RE::ActivateHandler* self, RE::ButtonEvent* e, RE::PlayerControlsData* data, RE::PlayerCharacter* player)
		{
			const auto& cfg = Settings::Get();
			if (e->IsDown()) {
				state = State::kIdle;
				RE::TESObjectREFR* aimed = nullptr;
				if (auto pick = RE::CrosshairPickData::GetSingleton()) aimed = pick->target.get().get();
				if (cfg.holdMenu && aimed) {
					auto own = OwnHorse(aimed);
					auto any = aimed->As<RE::Actor>();
					if (any && (own || (IsRideable(any) && !any->IsDead() && !any->IsHostileToActor(player) && !BelongsToOther(any)))) {
						horse = any->GetHandle();
						foreign = !own;
						held = false;
						state = State::kHorsePress;
						std::uint32_t id = ++seq;
						Later(500, [id] { if (seq == id && state == State::kHorsePress && !held) HorseHold(); });
						return;
					}
				}
				if (!aimed && cfg.quickMount) {
					auto now = Clock::now();
					if (now - lastEmptyTap < std::chrono::milliseconds(350)) {
						lastEmptyTap = {};
						if (auto a = HorseNearby(player)) {
							state = State::kSwallow;
							Mount(a->GetHandle());
							return;
						}
					} else {
						lastEmptyTap = now;
					}
				}
				if (auto a = aimed ? aimed->As<RE::Actor>() : nullptr; a && IsRideable(a))  // mounting a horse the game's way
					quietUntil = Clock::now() + std::chrono::milliseconds(1500);
				original(self, e, data);
				return;
			}
			if (state == State::kHorsePress) {
				if (e->IsHeld() && !held && e->HeldDuration() >= 0.5f) {
					HorseHold();
				} else if (e->IsUp()) {
					state = State::kIdle;
					++seq;
					if (!held) Mount(horse);
				}
				return;
			}
			if (state == State::kSwallow) {
				if (e->IsUp()) state = State::kIdle;
				return;
			}
			original(self, e, data);
		}

		static void ProcessButton(RE::ActivateHandler* self, RE::ButtonEvent* e, RE::PlayerControlsData* data)
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			if (!e || !player) {
				original(self, e, data);
				return;
			}
			// the Prisma stable menu takes keyboard / controller input itself; the game still hands Activate (E / A)
			// to this handler, so it is swallowed here - otherwise a door or item in the crosshair is used as well
			if (UI::IsOpen()) {
				state = State::kSwallow;
				return;
			}
			RE::NiPointer<RE::Actor> mount;
			bool mounted = player->GetMount(mount) && mount;
			// a press that started in one state finishes there (mounting / dismounting happens in between)
			if (!e->IsDown()) {
				if (state == State::kHorsePress) { OnFoot(self, e, data, player); return; }
				if (state == State::kMountedPress) {
					if (mounted) Mounted(self, e, data, player, mount.get());
					else if (e->IsUp()) state = State::kIdle;
					return;
				}
			}
			if (mounted) Mounted(self, e, data, player, mount.get());
			else {
				if (state == State::kMountedWait) state = State::kIdle;
				OnFoot(self, e, data, player);
			}
		}
	};

	void SwallowActivate()
	{
		ActivateHook::state = ActivateHook::State::kSwallow;  // called on the game thread (menu close)
	}

	void Install()
	{
		REL::Relocation<std::uintptr_t> vtbl{ RE::ActivateHandler::VTABLE[0] };
#ifdef BS_BUILD17
		// Skyrim 1.7.99+ added two PlayerInputHandler vfuncs before ProcessButton (0x04 -> 0x06), see the 1.7 CommonLib
		ActivateHook::original = vtbl.write_vfunc(REL::VersionShift(0x04, 2, SKSE::RUNTIME_SSE_1_7_99), ActivateHook::ProcessButton);
#else
		ActivateHook::original = vtbl.write_vfunc(0x4, ActivateHook::ProcessButton);
#endif
		// (chstyle: no PlayerCharacter::Update hook any more - the jump-off is the CH Papyrus sequence)
		logger::info("saddle: activate hook installed");
	}
}
