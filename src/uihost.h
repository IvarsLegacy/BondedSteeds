#pragma once
// 23.12.2026: one UI host for both Bonded Steeds views (stable menu, horse bars) - Prisma UI or Magelight UI.
// Both views keep talking to the Prisma UI interface (IVPrismaUI1). With Magelight UI the calls go through an adapter
// that implements that interface on Magelight's C API (MagelightUI_API.h); the pages stay in Data\PrismaUI\views\BondedSteeds.
// Taken from the Delicious in Skyrim adapter (DeliciousCore\src\uihost.cpp), same rules.
// Choice: BondedSteeds.ini [UI] Host = auto (default: Magelight UI when installed, else Prisma UI) | prisma | magelight.
#include "PrismaUI_API.h"

namespace BS::UIHost
{
	// the interface both views use; nullptr when neither host is installed. Safe to call repeatedly.
	PRISMA_UI_API::IVPrismaUI1* Acquire();

	// "Prisma UI", "Magelight UI" or "none" (after Acquire)
	const char* Name();

	// Magelight UI is the host: while a view has the UI, keyboard and mouse go to the page (the page sends them to the
	// DLL itself, see the key shim), only the controller still reaches the game's input sinks
	bool IsMagelight();
}
