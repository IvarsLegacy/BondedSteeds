#pragma once

// Bonded Steeds - riding checks without polling (23.12.2026)
// On foot nothing runs. Mounting is noticed through the player's animation events (every horse event leads to one
// mount check), loading a save while mounted through OnGameLoaded. While mounted, the trample / fall guard / horse bar
// check (Trample::Tick, 50 or 250 ms) and the riding XP (RideTick, 1 s) run from the player's own update on the game
// thread - no own thread. Dismounting is seen by the next of those checks.
namespace BS::Ride
{
	void Install();       // player update hook + object-loaded sink (kDataLoaded)
	void OnGameLoaded();  // after a load / new game: animation event sink on the player, mount check
	bool Riding();
}
