#pragma once

// Bonded Steeds - the stable register: every horse taken into the stable keeps its own level, XP, spent points and
// saddlebag. Stored per save in the SKSE co-save.
namespace BS
{
	enum Attr : int
	{
		kSpeed,
		kStamina,
		kRegen,
		kHealth,
		kBags,
		kTrample,
		kCourage,
		kSureFooted,
		kAttrCount
	};

	struct AttrInfo
	{
		const char* name;
		const char* text;
		int         maxPoints;
	};
	const AttrInfo& Info(int a);

	struct Horse
	{
		RE::FormID                    ref{ 0 };
		RE::FormID                    bag{ 0 };
		std::int32_t                  level{ 1 };
		float                         xp{ 0.0f };
		std::array<std::int32_t, kAttrCount> points{};
		std::array<float, kAttrCount> applied{};    // actor value amounts already put on the horse
		float                         fedXP{ 0.0f };  // XP from feeding on day fedDay
		float                         fedDay{ -1.0f };
	};

	inline constexpr std::int32_t kMaxLevel = 50;

	class Stable
	{
	public:
		static Stable& Get();

		std::vector<Horse> horses;
		RE::FormID         mainHorse{ 0 };
		bool               loadedRecord{ false };  // this save had a stable record in the co-save

		// the horse Call Horse brings (lock held): the main horse; if none is set, it is not in the stable any more, it is
		// no actor or it is dead, a new main horse is chosen (last ridden stable horse, else highest level) and logged.
		// A main horse that is only not reachable right now (unloaded temporary ref) stays main; another one is used once.
		RE::Actor* ResolveMain(const char* why);

		Horse* Find(const RE::Actor* a);
		Horse* FindByRef(RE::FormID id);
		bool   Add(RE::Actor* a, bool notify = true);
		bool   Remove(RE::Actor* a);
		int    PruneUnavailable();  // drops untouched (level 1, no XP/points/bag) auto-imported horses still held back by their home mod
		RE::Actor* NearestForeignHorse(float radius);  // closest living rideable animal near the player that is not in the stable
		// 1.0.4 "Find my horses": every living horse the player owns (player / player faction owner, or the last ridden
		// horse) that is not in the stable yet - only horses the game has in memory. Lock held. Nothing joins on its own.
		std::vector<RE::Actor*> OwnedNotInStable();

		static float XPNeeded(std::int32_t level);
		static std::int32_t TotalPoints(std::int32_t level);
		static std::int32_t FreePoints(const Horse& h);
		bool  Spend(Horse& h, int attr);
		void  AddXP(Horse& h, float xp, bool notify);
		void  Apply(Horse& h);                 // puts the attribute values on the loaded horse
		void  ApplyAllLoaded();
		static float BagCapacity(const Horse& h);
		std::string StatusText(const Horse& h);

		void Save(SKSE::SerializationInterface* s);
		void Load(SKSE::SerializationInterface* s, std::uint32_t version, std::uint32_t length);
		void Revert();

		std::mutex lock;
	};

	RE::Actor* ActorOf(RE::FormID id);
	bool IsRideable(RE::Actor* a);       // horses, unicorns: ActorTypeHorse on the actor base or the race
	bool IsOwnedByPlayer(RE::Actor* a);  // owner is the player or the player faction (bought horses)
	bool BelongsToOther(RE::Actor* a);   // a follower's or another NPC's horse: never offered, never taken in
	// 11.12. runde4: disabled through an enable parent - typically a horse of a player-home mod that is only switched on
	// once it is bought there (e.g. Torvi: White River Farm, Smoca: dt_hjertesten hall). Enable() fails on it
	// ("cannot enable an object with an enable state parent"), so it can not be called and is not taken in by the import.
	bool HeldByOwnerMod(RE::Actor* a);
}
