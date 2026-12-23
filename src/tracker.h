#pragma once

namespace BS
{
	void        RideTick();  // once a second while mounted (ride.cpp)
	void        RegisterEvents();
	std::string Feed(RE::Actor* horse);
}
