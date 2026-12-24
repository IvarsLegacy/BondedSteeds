// Trample: while the player gallops on a horse of the stable, enemies right in front of the horse are run down -
// they take damage and are knocked over. Damage and force grow with the horse's Trample points; unicorns hit harder.
// 10.12. rework after Convenient Horses (CHHorseChargePushEffectScript): collision = mount + target hitbox extents in the
// heading direction + speed * precognition time, heading cone 40 deg (force/damage fall off to 1/3 at the cone edge),
// z overlap of the hitboxes; on a hit: impact sound, camera shake, PushActorAway-like knock (KnockExplosion with
// force base + 0.01 * speed), controller vibration (Game.ShakeController), damage = (base + maxHP * pct) * armor * angle,
// horse stamina cost. Log lines "trample: ..." for gallop start/end (measured speed), hits and near misses.
// 11.12. perf pass: the 20 Hz tick only runs while the player rides a stable horse that needs it (Trample on or
// Sure-Footed points); otherwise one cheap mount check every 250 ms. The target search walks the actor process lists
// (high + middle-high) instead of every reference in the loaded cells; same 700 unit radius and the same filters.
// Sounds, unicorn race test and the gallop branch's anim lookups are cached / only done while galloping.
#include "trample.h"
#include "perf.h"
#include "settings.h"
#include "stable.h"
#include "hud.h"

#include <cmath>
#include <map>

namespace BS::Trample
{
	static RE::NiPoint3 g_lastPos{};
	static RE::FormID g_lastMount = 0;
	static std::chrono::steady_clock::time_point g_lastTime{};
	static std::map<RE::FormID, std::chrono::steady_clock::time_point> g_cooldown;
	static std::map<RE::FormID, std::chrono::steady_clock::time_point> g_nearLog;

	struct GallopState
	{
		bool  on{ false };
		float maxSpeed{ 0.0f };
		int   hits{ 0 };
		int   quietTicks{ 0 };
	};
	static GallopState g_gallop;

	// written on the game thread (Tick), read by the scheduler thread / the ride tracker
	static std::atomic_bool g_mounted{ false };  // the player sits on any mount
	static std::atomic_bool g_fast{ false };     // ... a stable horse with Trample on or Sure-Footed points: 20 Hz

	constexpr float kTickSeconds = 0.05f;    // 20 Hz check (old: 10 Hz)
	constexpr int   kIdleTickMs = 250;       // not riding (or nothing to do): only the mount check, 4 Hz
	constexpr float kPrecognition = 0.15f;   // CH 0.1 s with a tight Papyrus loop; one 50 ms tick more here
	constexpr float kAngleTolerance = 40.0f; // CH AngleTolerance
	constexpr float kAngleScale = 0.666f;    // CH AngleScaleFactor
	constexpr float kShakeDuration = 0.25f;  // CH ShakeDuration

	// hitbox from the object bounds (like CH GetWidth/GetLength/GetHeight * GetScale), with sane fallbacks
	struct Box
	{
		float w, l, h;
	};
	static Box BoxOf(RE::Actor* a, Box fallback)
	{
		Box b = fallback;
		auto mn = a->GetBoundMin(), mx = a->GetBoundMax();
		float s = a->GetScale();
		if (s <= 0.01f || s > 20.0f) s = 1.0f;
		float w = (mx.x - mn.x) * s, l = (mx.y - mn.y) * s, h = (mx.z - mn.z) * s;
		if (w > 5.0f && w < 3000.0f) b.w = w;
		if (l > 5.0f && l < 3000.0f) b.l = l;
		if (h > 5.0f && h < 3000.0f) b.h = h;
		return b;
	}

	static float NormAngle(float a)
	{
		constexpr float pi = 3.14159265f;
		while (a > pi) a -= 2.0f * pi;
		while (a < -pi) a += 2.0f * pi;
		return a;
	}

	static float GameSetting(const char* name, float def)
	{
		if (auto gs = RE::GameSettingCollection::GetSingleton())
			if (auto s = gs->GetSetting(name)) return s->GetFloat();
		return def;
	}

	// Game.ShakeController (global native) - the rumble Convenient Horses gives on every hit
	static void ShakeController(float left, float right, float duration)
	{
		auto vm = BS::PapyrusVM();
		if (!vm) return;
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
		auto args = RE::MakeFunctionArguments(static_cast<float>(left), static_cast<float>(right), static_cast<float>(duration));
		vm->DispatchStaticCall("Game"sv, "ShakeController"sv, args, cb);
	}

	// impact sound from Skyrim.esm (load-order independent): heavy blunt hit, giant club thud for big targets
	static void PlayImpact(RE::Actor* target, bool big, float volume)
	{
		auto dh = RE::TESDataHandler::GetSingleton();
		auto am = RE::BSAudioManager::GetSingleton();
		if (!dh || !am) return;
		// resolved once (the plugin name lookup walks the whole file list): WPNImpactCrGiantClubVsFlesh / WPNImpactBlunt2HandVsFlesh
		static RE::BGSSoundDescriptorForm* const bigDesc = dh->LookupForm<RE::BGSSoundDescriptorForm>(0xC52F7, "Skyrim.esm");
		static RE::BGSSoundDescriptorForm* const smallDesc = dh->LookupForm<RE::BGSSoundDescriptorForm>(0xE4CAD, "Skyrim.esm");
		auto desc = big ? bigDesc : smallDesc;
		if (!desc) return;
		RE::BSSoundHandle h;
		if (!BS::SoundFromDescriptor(am, h, desc)) return;
		h.SetPosition(target->GetPosition());
		if (auto node = target->Get3D()) h.SetObjectToFollow(node);
		h.SetVolume(std::clamp(volume, 0.3f, 1.0f));
		h.Play();
	}

	static const char* NameOf(RE::Actor* a)
	{
		const char* n = a ? a->GetDisplayFullName() : nullptr;
		return n && *n ? n : "?";
	}

	static bool IsUnicorn(RE::Actor* a)
	{
		// cached per race (was: a std::string of the race name on every galloping tick)
		static RE::TESRace* lastRace = nullptr;
		static bool lastResult = false;
		auto race = a->GetRace();
		if (race && race == lastRace) return lastResult;
		const char* id = race ? race->GetFormEditorID() : nullptr;
		const char* name = race ? race->GetName() : nullptr;
		bool r = (id && std::string_view(id).find("nicorn") != std::string_view::npos) || (name && std::string_view(name).find("nicorn") != std::string_view::npos);
		lastRace = race;
		lastResult = r;
		return r;
	}

	// Sure-Footed: when the ridden horse lands after a fall, part of the health horse and rider lost is given back
	// (8% per point, up to 80% at 10 points).
	struct FallState
	{
		bool  air{ false };
		float horseHP{ 0.0f };
		float riderHP{ 0.0f };
		int   landTicks{ 0 };
	};
	static FallState g_fall;

	static void FallGuard(RE::PlayerCharacter* player, RE::Actor* mount, int pts)
	{
		auto hp = [](RE::Actor* a) { return a->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth); };
		if (pts <= 0) {
			g_fall = {};
			return;
		}
		if (mount->IsInMidair()) {
			g_fall.air = true;
			g_fall.landTicks = 0;
			g_fall.horseHP = hp(mount);
			g_fall.riderHP = hp(player);
			return;
		}
		if (g_fall.air) {
			g_fall.air = false;
			g_fall.landTicks = 3;
			return;
		}
		if (g_fall.landTicks > 0 && --g_fall.landTicks == 0) {
			float frac = (std::min)(0.08f * static_cast<float>(pts), 0.8f);
			float lostH = g_fall.horseHP - hp(mount), lostR = g_fall.riderHP - hp(player);
			if (lostH > 1.0f && !mount->IsDead())
				BS::RestoreAV(mount->AsActorValueOwner(), RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, lostH * frac);
			if (lostR > 1.0f && !player->IsDead())
				BS::RestoreAV(player->AsActorValueOwner(), RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, lostR * frac);
			if (lostH > 1.0f || lostR > 1.0f) logger::info("sure-footed: horse lost {:.0f}, rider {:.0f}, gave back {:.0f}%", lostH, lostR, frac * 100.0f);
		}
	}

	bool PlayerMounted() { return g_mounted.load(std::memory_order_relaxed); }

	// cooldown / near-miss maps: expired entries are dropped (was: cleared completely at 200 entries)
	static void PruneExpired(std::chrono::steady_clock::time_point now)
	{
		if (g_cooldown.size() > 64) std::erase_if(g_cooldown, [&](const auto& e) { return e.second <= now; });
		if (g_nearLog.size() > 64) std::erase_if(g_nearLog, [&](const auto& e) { return e.second <= now; });
	}

	void Tick()
	{
		Perf::Scope perf("trample.tick");
		auto player = RE::PlayerCharacter::GetSingleton();
		const auto& cfg = Settings::Get();
		if (!player || !player->Is3DLoaded()) return;
		RE::NiPointer<RE::Actor> mountPtr;
		if (!player->GetMount(mountPtr) || !mountPtr) {
			if (g_gallop.on) logger::info("trample: gallop end (dismounted), max speed {:.0f} u/s, hits {}", g_gallop.maxSpeed, g_gallop.hits);
			g_gallop = {};
			g_lastMount = 0;
			g_mounted = false;
			g_fast = false;
			Hud::Update(nullptr);
			return;
		}
		g_mounted = true;
		RE::Actor* mount = mountPtr.get();
		Hud::Update(mount);  // runde4: horse health / stamina bars (any mount, throttled to 5 updates/s inside)
		int pts, sure;
		{
			auto& st = Stable::Get();
			std::scoped_lock l(st.lock);
			Horse* h = st.Find(mount);
			if (!h) {
				g_fast = false;  // not (yet) a stable horse: the ride tracker may take it in, checked again in 250 ms
				return;
			}
			pts = h->points[kTrample];
			sure = h->points[kSureFooted];
		}
		g_fast = cfg.trample || sure > 0;
		FallGuard(player, mount, sure);
		auto now = std::chrono::steady_clock::now();
		auto pos = mount->GetPosition();
		float speed = 0.0f;
		if (g_lastMount == mount->GetFormID()) {
			float dt = std::chrono::duration<float>(now - g_lastTime).count();
			if (dt > 0.01f && dt < 1.0f) speed = std::hypot(pos.x - g_lastPos.x, pos.y - g_lastPos.y) / dt;
		}
		g_lastMount = mount->GetFormID();
		g_lastPos = pos;
		g_lastTime = now;
		if (!cfg.trample) return;

		bool sprinting = mount->AsActorState()->IsSprinting();
		// CH only needs IsSprinting(); the measured speed guards against standing sprints and mods without the flag
		bool galloping = (sprinting && speed > 250.0f) || speed > 700.0f;
		if (!galloping) {
			if (g_gallop.on && ++g_gallop.quietTicks >= 10) {
				logger::info("trample: gallop end, max speed {:.0f} u/s, hits {}", g_gallop.maxSpeed, g_gallop.hits);
				g_gallop = {};
			}
			return;
		}
		Perf::Scope perfGallop("trample.gallop");
		float animSpeed = 0.0f;  // only needed while galloping (log line, precognition speed)
		mount->GetGraphVariableFloat("Speed", animSpeed);
		g_gallop.quietTicks = 0;
		if (!g_gallop.on) {
			g_gallop.on = true;
			logger::info("trample: gallop start, speed {:.0f} u/s (anim Speed {:.0f}), sprint {}, trample points {}", speed, animSpeed, sprinting, pts);
		}
		g_gallop.maxSpeed = (std::max)(g_gallop.maxSpeed, speed);
		float mSpeed = (std::max)(speed, animSpeed);

		float heading = mount->GetAngleZ();
		bool unicorn = IsUnicorn(mount);
		Box mb = BoxOf(mount, { 70.0f, 230.0f, 170.0f });
		float mountTop = pos.z + mb.h;
		static std::vector<std::pair<RE::Actor*, float>> hits;  // target, heading angle (deg); reused (game thread only)
		hits.clear();
		// candidates: the actors in the high / middle-high process lists (every loaded actor near the player) within
		// 700 units of the horse (3D distance, like TES::ForEachReferenceInRange did over all references of the cells)
		auto check = [&](RE::Actor* a) {
			if (!a || a == player || a == mount || a->IsDead() || !a->Is3DLoaded() || a->IsPlayerTeammate() || a->IsInKillMove())
				return;
			if (pos.GetSquaredDistance(a->GetPosition()) > 700.0f * 700.0f) return;
			if (a->IsCommandedActor()) {
				auto boss = a->GetCommandingActor();
				if (boss && (boss.get() == player || boss->IsPlayerTeammate())) return;
			}
			{
				RE::NiPointer<RE::Actor> rider;  // a horse somebody rides, or another horse of the stable
				if (a->GetMountedBy(rider) && rider && (rider.get() == player || rider->IsPlayerTeammate())) return;
			}
			if (!cfg.trampleAll && !a->IsHostileToActor(player)) return;
			auto p = a->GetPosition();
			float dx = p.x - pos.x, dy = p.y - pos.y;
			float dist = std::hypot(dx, dy);
			float ang = NormAngle(std::atan2(dx, dy) - heading);
			float angDeg = std::abs(ang) * 57.29578f;
			Box tb = BoxOf(a, { 50.0f, 50.0f, 128.0f });
			float mExt = std::sqrt(std::pow(mb.w * 0.5f * std::sin(ang), 2.0f) + std::pow(mb.l * 0.5f * std::cos(ang), 2.0f));
			float tExt = (std::max)(tb.w, tb.l) * 0.5f;
			float need = mExt + tExt + mSpeed * kPrecognition;
			bool zOk = pos.z < p.z + tb.h && p.z < mountTop;
			if (dist <= need && angDeg <= kAngleTolerance && zOk) {
				hits.emplace_back(a, angDeg);
			} else if (dist <= need + 250.0f && angDeg <= 70.0f) {
				auto& t = g_nearLog[a->GetFormID()];
				if (now >= t) {
					t = now + std::chrono::seconds(3);
					logger::info("trample: near miss {} [{:08X}] dist {:.0f} (needs {:.0f}), angle {:.0f}, dz {:.0f}", NameOf(a), a->GetFormID(), dist, need, angDeg, p.z - pos.z);
				}
			}
		};
		if (auto pl = RE::ProcessLists::GetSingleton()) {
			for (auto* list : { &pl->highActorHandles, &pl->middleHighActorHandles })
				for (auto& handle : *list)
					if (auto ap = handle.get()) check(ap.get());
		}
		PruneExpired(now);
		if (hits.empty()) return;
		{
			// never trample another horse of the stable
			auto& st = Stable::Get();
			std::scoped_lock l(st.lock);
			std::erase_if(hits, [&](auto& e) { return st.Find(e.first) != nullptr; });
		}
		float armorScale = GameSetting("fArmorScalingFactor", 0.12f), armorMax = GameSetting("fMaxArmorRating", 80.0f);
		bool shook = false;
		for (auto& [a, angDeg] : hits) {
			auto& until = g_cooldown[a->GetFormID()];
			if (now < until) continue;
			until = now + std::chrono::milliseconds(1500);
			float hm = 1.0f - (angDeg * kAngleScale) / kAngleTolerance;  // 1 straight ahead .. 1/3 at the cone edge
			auto race = a->GetRace();
			// 10.12. crash fix: never Actor::IsDragon()/HasKeywordWithType (bad default object in some load orders)
			bool big = race && (race->data.raceSize.get() >= RE::RACE_SIZE::kLarge || race->HasKeywordString("ActorTypeDragon"));
			auto avo = a->AsActorValueOwner();
			float hpBefore = avo->GetActorValue(RE::ActorValue::kHealth);

			// 1. sound first (CH: "or it will be out of sync"), camera shake
			PlayImpact(a, big, hm);
			if (!shook) RE::ShakeCamera(0.45f * hm, player->GetPosition(), kShakeDuration);
			// 2. knock back: PushActorAway-like ragdoll, CH push force = base + 0.01 * speed * angle * mult
			float force = 0.0f;
			// 1.0.2 (crash report 24.12., mounted combat): never knock over somebody who sits on a mount, a horse that
			// is ridden, or somebody who is already down / ragdolled / bleeding out - they only take the damage
			bool noKnock = a->IsOnMount() || a->IsInRagdollState() || a->IsInMidair() ||
			               a->AsActorState()->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || a->AsActorState()->IsBleedingOut();
			if (!noKnock) {
				RE::NiPointer<RE::Actor> rider;
				noKnock = a->GetMountedBy(rider) && rider;
			}
			if (auto proc = a->GetActorRuntimeData().currentProcess; !big && !noKnock && proc) {
				force = (4.0f + 0.012f * mSpeed * hm) * (1.0f + 0.06f * static_cast<float>(pts)) * (unicorn ? 1.25f : 1.0f);
				force = std::clamp(force, 3.0f, 25.0f);
				float fx = std::sin(heading), fy = std::cos(heading);
				RE::NiPoint3 from{ pos.x - fx * 40.0f, pos.y - fy * 40.0f, pos.z - 40.0f };  // a bit behind and below: away + slightly up
				proc->KnockExplosion(a, from, force);
			}
			// 3. controller vibration (once per tick)
			if (!shook) ShakeController((std::max)(0.5f, hm), (std::max)(0.5f, hm), kShakeDuration);
			shook = true;
			// 4. damage: (base + maxHP * pct) reduced by armor and angle; Trample points raise both
			float maxHP = avo->GetPermanentActorValue(RE::ActorValue::kHealth);
			if (maxHP < hpBefore) maxHP = hpBefore;
			float armor = std::clamp(avo->GetActorValue(RE::ActorValue::kDamageResist) * armorScale, 0.0f, armorMax);
			float base = 12.0f + 4.0f * static_cast<float>(pts);
			float pct = 0.10f + 0.02f * static_cast<float>(pts);
			float damage = (base + maxHP * pct) * (1.0f - armor * 0.01f) * hm * (unicorn ? 1.5f : 1.0f);
			if (damage > 0.0f) BS::RestoreAV(avo, RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, -damage);
			// 5. horse stamina cost (fixed 8 * angle; never health, never the rider)
			BS::RestoreAV(mount->AsActorValueOwner(), RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kStamina, -8.0f * hm);
			++g_gallop.hits;
			logger::info("trample: HIT {} [{:08X}] speed {:.0f} angle {:.0f} -> damage {:.0f} (hp {:.0f} -> {:.0f}, armor {:.0f}%), force {:.1f}{}",
				NameOf(a), a->GetFormID(), mSpeed, angDeg, damage, hpBefore, avo->GetActorValue(RE::ActorValue::kHealth), armor, force,
				big ? " (large: no knockback)" : noKnock ? " (mounted / down: no knockback)" : "");
			if (Stable::Get().lock.try_lock()) {
				if (auto h = Stable::Get().Find(mount)) Stable::Get().AddXP(*h, 3.0f, true);
				Stable::Get().lock.unlock();
			}
		}
	}

	// 23.12. no own thread any more: ride.cpp calls Tick from the player's update, only while the player is mounted -
	// every 50 ms on a stable horse that needs it, otherwise every 250 ms (horse bars only)
	int IntervalMs() { return g_fast.load(std::memory_order_relaxed) ? static_cast<int>(kTickSeconds * 1000.0f) : kIdleTickMs; }
}
