#include "settings.h"
#include <Windows.h>

namespace BS
{
	static constexpr const char* kIni = "Data\\SKSE\\Plugins\\BondedSteeds.ini";

	Settings& Settings::Get()
	{
		static Settings s;
		return s;
	}

	static float ReadF(const char* sec, const char* key, float def)
	{
		char buf[64]{};
		GetPrivateProfileStringA(sec, key, "", buf, sizeof(buf), kIni);
		if (!buf[0]) return def;
		try { return std::stof(buf); } catch (...) { return def; }
	}

	void Settings::Load()
	{
		callMenu = GetPrivateProfileIntA("General", "CallMenu", callMenu, kIni) != 0;
		notifications = GetPrivateProfileIntA("General", "Notifications", notifications, kIni) != 0;
		saddlebagLimit = GetPrivateProfileIntA("General", "SaddlebagLimit", saddlebagLimit, kIni) != 0;
		protect = GetPrivateProfileIntA("General", "ProtectHorses", protect, kIni) != 0;
		travel = GetPrivateProfileIntA("General", "FastTravelWithHorse", travel, kIni) != 0;
		saddleLoot = GetPrivateProfileIntA("Saddle", "Loot", saddleLoot, kIni) != 0;
		saddleTalk = GetPrivateProfileIntA("Saddle", "Talk", saddleTalk, kIni) != 0;
		holdMenu = GetPrivateProfileIntA("Controls", "HoldMenu", holdMenu, kIni) != 0;
		quickDismount = GetPrivateProfileIntA("Controls", "QuickDismount", quickDismount, kIni) != 0;
		quickMount = GetPrivateProfileIntA("Controls", "QuickMount", quickMount, kIni) != 0;
		trample = GetPrivateProfileIntA("Trample", "Enabled", trample, kIni) != 0;
		trampleAll = GetPrivateProfileIntA("Trample", "NonHostile", trampleAll, kIni) != 0;
		xpMult = std::clamp(ReadF("Levels", "XPMultiplier", xpMult), 0.1f, 10.0f);
		feedDailyCap = std::clamp(ReadF("Levels", "FeedDailyXPCap", feedDailyCap), 0.0f, 2000.0f);
		hudBars = GetPrivateProfileIntA("HUD", "HorseBars", hudBars, kIni) != 0;
		hudX = std::clamp(ReadF("HUD", "PositionX", hudX), 0.0f, 100.0f);
		hudY = std::clamp(ReadF("HUD", "PositionY", hudY), 0.0f, 100.0f);
		hudScale = std::clamp(ReadF("HUD", "Scale", hudScale), 0.5f, 2.0f);
	}

	void Settings::Save() const
	{
		auto w = [](const char* sec, const char* key, const std::string& v) { WritePrivateProfileStringA(sec, key, v.c_str(), kIni); };
		WritePrivateProfileStringA("General", "AutoImport", nullptr, kIni);  // runde4b: removed (no automatic joining any more)
		w("General", "CallMenu", callMenu ? "1" : "0");
		w("General", "Notifications", notifications ? "1" : "0");
		w("General", "SaddlebagLimit", saddlebagLimit ? "1" : "0");
		w("General", "ProtectHorses", protect ? "1" : "0");
		w("General", "FastTravelWithHorse", travel ? "1" : "0");
		w("Saddle", "Loot", saddleLoot ? "1" : "0");
		w("Saddle", "Talk", saddleTalk ? "1" : "0");
		w("Controls", "HoldMenu", holdMenu ? "1" : "0");
		w("Controls", "QuickDismount", quickDismount ? "1" : "0");
		w("Controls", "QuickMount", quickMount ? "1" : "0");
		w("Trample", "Enabled", trample ? "1" : "0");
		w("Trample", "NonHostile", trampleAll ? "1" : "0");
		w("Levels", "XPMultiplier", std::format("{:.2f}", xpMult));
		w("Levels", "FeedDailyXPCap", std::format("{:.0f}", feedDailyCap));
		w("HUD", "HorseBars", hudBars ? "1" : "0");
		w("HUD", "PositionX", std::format("{:.1f}", hudX));
		w("HUD", "PositionY", std::format("{:.1f}", hudY));
		w("HUD", "Scale", std::format("{:.2f}", hudScale));
	}
}
