#pragma once

namespace BS::UI
{
	void Init();       // after SKSE PostLoad: creates the Prisma view (does nothing without Prisma UI)
	bool Available();
	bool Open();       // shows the stable menu; false when Prisma UI is missing
	bool OpenFor(RE::Actor* horse);  // stable menu with this horse selected (its action page, Training ready)
	bool OpenSkills(RE::Actor* horse);  // skills-only menu of this stable horse (quick menu "Skills..."); Back closes
	bool IsOpen();     // the stable menu is on screen (Activate must not reach the world then)
	void Refresh();    // redraw after a Papyrus action (feeding)
}
