#pragma once

namespace BS::Trample
{
	// one check on the game thread (called by ride.cpp only while the player is mounted, plus once after dismounting):
	// trample targets while galloping, Sure-Footed fall guard, horse bars. Resets its state when the player is on foot.
	void Tick();
	int  IntervalMs();     // 50 ms on a stable horse with Trample on (or Sure-Footed points), otherwise 250 ms
	bool PlayerMounted();  // last state Tick saw (any mount)
}
