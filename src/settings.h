#pragma once

// Bonded Steeds settings (Data/SKSE/Plugins/BondedSteeds.ini, changed in the SKSE Menu Framework page)
namespace BS
{
	struct Settings
	{
		bool  callMenu{ true };        // Call Horse opens the horse choice (off: always the main horse)
		bool  notifications{ true };
		float xpMult{ 1.0f };
		float feedDailyCap{ 120.0f };  // XP per horse and day from feeding
		bool  saddlebagLimit{ true };
		bool  trample{ true };         // galloping horses run enemies down
		bool  trampleAll{ false };     // also people who are not hostile
		bool  protect{ true };         // horses of the stable are knocked out instead of killed
		bool  travel{ true };          // fast travel takes the following / nearby horse along
		bool  saddleLoot{ true };      // Activate on horseback harvests / picks up / opens containers
		bool  saddleTalk{ true };      // Activate on horseback talks to people
		bool  holdMenu{ true };        // hold Activate at your horse (not mounted): Follow / Wait / Saddlebags / Feed
		bool  quickDismount{ true };   // double-tap Activate on horseback: jump off backwards
		bool  quickMount{ true };      // double-tap Activate near your horse (nothing aimed at): mount it
		bool  hudBars{ true };         // runde4: health + stamina bars of the ridden horse (Prisma UI widget)
		float hudX{ 50.0f };           // 1.0.2 (player wish): centre of the bars, % of the screen width from the left
		float hudY{ 11.5f };           // ... bottom edge, % of the screen height from the bottom
		float hudScale{ 1.0f };        // ... size (0.5 - 2)

		static Settings& Get();
		void Load();
		void Save() const;
	};
}
