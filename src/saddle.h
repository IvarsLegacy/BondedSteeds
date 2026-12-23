#pragma once

// Bonded Steeds - using things from the saddle: tapping Activate on horseback harvests plants, picks up items,
// opens containers and talks to people in front of the horse. Holding it dismounts; with nothing there it is unchanged.
namespace BS::Saddle
{
	void Install();
	// the next Activate release / hold (key that just closed a menu) is ignored; the next press works normally again
	void SwallowActivate();
}
