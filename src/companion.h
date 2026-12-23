#pragma once

// Bonded Steeds - follow / wait, fast travel with the horse, protection (knocked out instead of killed)
namespace BS::Companion
{
	RE::Actor* FollowingHorse();         // the horse in the follow alias, or nullptr
	bool IsFollowing(RE::Actor* horse);
	void Start();                         // event sinks + protection check
	void DispatchHorse(const char* fn, RE::Actor* horse);  // BS_Actions.<fn>(horse)
}
