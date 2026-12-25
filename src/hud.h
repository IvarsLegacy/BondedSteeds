#pragma once

// Bonded Steeds - small HUD widget (Prisma UI): health and stamina of the horse the player rides (runde4, 11.12.2026).
namespace BS::Hud
{
	void Init();                    // after kDataLoaded: creates the hidden Prisma view (does nothing without Prisma UI)
	void Update(RE::Actor* mount);  // game thread, called by the riding check (4-20 Hz); nullptr = not riding
	void Refresh();                 // setting changed / a menu opened or closed: evaluate again at once (game thread)
	void Preview();                 // 1.0.2: position / size changed - apply it (shows the bars while the preview is on)
	void SetPreview(bool on);       // 1.0.2: preview / move mode: bars visible with sample values, also while menus are open
	bool PreviewOn();
}
