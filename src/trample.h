#pragma once

namespace BS::Trample
{
	// starts the check: 20 Hz while the player rides a stable horse with Trample on (or Sure-Footed points), otherwise a
	// cheap mount check every 250 ms; the target search itself only runs while galloping
	void Start();
	bool PlayerMounted();  // last state the check saw (any mount); read by the ride tracker to skip its tick on foot
}
