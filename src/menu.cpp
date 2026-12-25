// Bonded Steeds page for SKSE Menu Framework: settings and the stable (levels, points). Optional.
#include "menu.h"
#include "SKSEMenuFramework.h"
#include "perf.h"
#include "settings.h"
#include "stable.h"
#include "hud.h"
#include "companion.h"

#include <thread>

namespace BS::Menu
{
	namespace
	{
		// 11.12. perf pass: a dragged slider changes its value on every frame - the INI (15 WritePrivateProfileString
		// calls, each one opens and rewrites the file) was written on every one of those frames. Now checkboxes and
		// buttons still save at once; slider changes are saved when the slider is let go, at the latest every 0.5 s.
		bool                                  g_sliderDirty = false;
		std::chrono::steady_clock::time_point g_lastSave{};

		void __stdcall RenderSettings()
		{
			Perf::Scope perf("mcm.settings");
			auto& s = Settings::Get();
			bool changed = false;
			bool sliderChanged = false, sliderActive = false;
			ImGuiMCP::SeparatorText("Horse call");
			changed |= ImGuiMCP::Checkbox("Call Horse opens the stable menu (off: always calls the main horse - also switchable in the stable menu itself; with the menu off, skill points: hold Activate at your horse -> Skills...)", &s.callMenu);
			ImGuiMCP::SeparatorText("Controls (Activate: A on the controller, E on the keyboard - remapped keys work too)");
			changed |= ImGuiMCP::Checkbox("Hold Activate at your horse: Follow / Wait / Saddlebags / Feed", &s.holdMenu);
			changed |= ImGuiMCP::Checkbox("Double-tap Activate on horseback: jump off backwards", &s.quickDismount);
			changed |= ImGuiMCP::Checkbox("Double-tap Activate near your horse: mount it (quick mount)", &s.quickMount);
			ImGuiMCP::SeparatorText("HUD");
			if (ImGuiMCP::Checkbox("Show health and stamina of the horse you ride (needs Prisma UI or Magelight UI)", &s.hudBars)) {
				changed = true;
				Hud::Refresh();
			}
			// 1.0.2 (player wish): place and size the horse bars - preview / move mode like Delicious in Skyrim
			{
				bool hudMoved = false;
				bool preview = Hud::PreviewOn();
				if (ImGuiMCP::Checkbox("Preview: show the horse bars now (also while this menu is open; turns off 10 s after it closes)", &preview))
					Hud::SetPreview(preview);
				ImGuiMCP::SetNextItemWidth(260.0f);
				hudMoved |= ImGuiMCP::SliderFloat("Horse bars: left - right", &s.hudX, 0.0f, 100.0f, "%.0f %%");
				sliderActive |= ImGuiMCP::IsItemActive();
				if (ImGuiMCP::IsItemDeactivatedAfterEdit()) Hud::Refresh();  // last slider value (Preview() is throttled)
				ImGuiMCP::SetNextItemWidth(260.0f);
				hudMoved |= ImGuiMCP::SliderFloat("Horse bars: height above the bottom", &s.hudY, 0.0f, 95.0f, "%.0f %%");
				sliderActive |= ImGuiMCP::IsItemActive();
				if (ImGuiMCP::IsItemDeactivatedAfterEdit()) Hud::Refresh();  // last slider value (Preview() is throttled)
				ImGuiMCP::SetNextItemWidth(260.0f);
				hudMoved |= ImGuiMCP::SliderFloat("Horse bars: size", &s.hudScale, 0.5f, 2.0f, "%.2fx");
				sliderActive |= ImGuiMCP::IsItemActive();
				if (ImGuiMCP::IsItemDeactivatedAfterEdit()) Hud::Refresh();  // last slider value (Preview() is throttled)
				if (ImGuiMCP::Button("Reset position and size")) {
					s.hudX = 50.0f;
					s.hudY = 11.5f;
					s.hudScale = 1.0f;
					hudMoved = true;
					changed = true;
					Hud::Refresh();
				}
				if (hudMoved) {
					sliderChanged = true;
					if (!Hud::PreviewOn()) Hud::SetPreview(true);  // moving them turns the preview on
					Hud::Preview();
				}
			}
			ImGuiMCP::SeparatorText("Stable");
			ImGuiMCP::TextWrapped("Horses join your stable only when you add them: hold Activate at the horse (or use Call Horse on its back) -> Take into your stable, or + Add nearby horse.");
			changed |= ImGuiMCP::Checkbox("Saddlebags have a weight limit", &s.saddlebagLimit);
			if (ImGuiMCP::Checkbox("Horses are knocked out instead of killed", &s.protect)) {
				changed = true;
				Companion::RequestProtect();
			}
			changed |= ImGuiMCP::Checkbox("Fast travel takes your horse along (following or close by)", &s.travel);
			changed |= ImGuiMCP::Checkbox("Harvest, pick up and loot from the saddle (Activate)", &s.saddleLoot);
			changed |= ImGuiMCP::Checkbox("Talk to people from the saddle (Activate)", &s.saddleTalk);
			changed |= ImGuiMCP::Checkbox("Galloping horses run enemies down (Trample)", &s.trample);
			changed |= ImGuiMCP::Checkbox("Trample also hits people who are not hostile", &s.trampleAll);
			changed |= ImGuiMCP::Checkbox("Notifications (level up, joining the stable)", &s.notifications);
			if (ImGuiMCP::Button("Add the horse next to me")) {
				SKSE::GetTaskInterface()->AddTask([] {
					auto& st = Stable::Get();
					std::scoped_lock l(st.lock);
					if (auto a = st.NearestForeignHorse(800.0f); a && st.Add(a, false)) {
						if (auto h = st.Find(a)) st.Apply(*h);
						RE::DebugNotification(std::format("{} joins your stable.", a->GetDisplayFullName()).c_str());
					} else {
						RE::DebugNotification("There is no horse next to you that is not in your stable yet.");
					}
				});
			}
			ImGuiMCP::SeparatorText("Levels");
			ImGuiMCP::SetNextItemWidth(260.0f);
			sliderChanged |= ImGuiMCP::SliderFloat("XP multiplier", &s.xpMult, 0.1f, 5.0f, "%.1fx");
			sliderActive |= ImGuiMCP::IsItemActive();
			ImGuiMCP::SetNextItemWidth(260.0f);
			sliderChanged |= ImGuiMCP::SliderFloat("Feeding XP per horse and day", &s.feedDailyCap, 0.0f, 500.0f, "%.0f");
			sliderActive |= ImGuiMCP::IsItemActive();
			g_sliderDirty |= sliderChanged;
			const auto now = std::chrono::steady_clock::now();
			if (changed || (g_sliderDirty && (!sliderActive || now - g_lastSave >= std::chrono::milliseconds(500)))) {
				s.Save();
				g_sliderDirty = false;
				g_lastSave = now;
			}
		}

		void __stdcall RenderStable()
		{
			Perf::Scope perf("mcm.stable");
			auto& st = Stable::Get();
			std::scoped_lock l(st.lock);
			if (st.horses.empty()) {
				ImGuiMCP::TextWrapped("No horses in your stable yet. Hold Activate at your horse -> Take into your stable, or use \"Add the horse next to me\" in Settings.");
				return;
			}
			int i = 0;
			RE::FormID makeMain = 0;
			RE::FormID releaseRef = 0;
			for (auto& h : st.horses) {
				auto a = ActorOf(h.ref);
				std::string title = std::format("{}  -  level {}{}###horse{}", a ? a->GetDisplayFullName() : "Horse", h.level, h.ref == st.mainHorse ? "  (main)" : "", i);
				if (ImGuiMCP::CollapsingHeader(title.c_str())) {
					ImGuiMCP::PushID(i);
					if (h.level < kMaxLevel) {
						float f = h.xp / Stable::XPNeeded(h.level);
						std::string ov = std::format("{:.0f} / {:.0f} XP", h.xp, Stable::XPNeeded(h.level));
						ImGuiMCP::ProgressBar(f, ImGuiMCP::ImVec2(-1.0f, 0.0f), ov.c_str());
					} else {
						ImGuiMCP::TextUnformatted("Fully trained");
					}
					if (Stable::FreePoints(h) > 0)
						ImGuiMCP::Text("Free points: %d", Stable::FreePoints(h));
					else if (h.level < kMaxLevel)
						ImGuiMCP::TextWrapped("No free points to spend - the next point comes with level %d (ride or feed this horse).", h.level + 1);
					else
						ImGuiMCP::TextUnformatted("All points are spent.");
					for (int k = 0; k < kAttrCount; ++k) {
						ImGuiMCP::PushID(k);
						bool can = Stable::FreePoints(h) > 0 && h.points[k] < Info(k).maxPoints;
						if (can) {
							if (ImGuiMCP::SmallButton("+")) {
								// actor values only change on the game thread
								RE::FormID ref = h.ref;
								SKSE::GetTaskInterface()->AddTask([ref, k] {
									auto& s = Stable::Get();
									std::scoped_lock l2(s.lock);
									if (auto hh = s.FindByRef(ref)) s.Spend(*hh, k);
								});
							}
						} else {
							ImGuiMCP::SmallButton(" ");
						}
						ImGuiMCP::SameLine();
						ImGuiMCP::Text("%s  %d/%d  - %s", Info(k).name, h.points[k], Info(k).maxPoints, Info(k).text);
						ImGuiMCP::PopID();
					}
					ImGuiMCP::Text("Saddlebags: %.0f carry weight", Stable::BagCapacity(h));
					if (h.ref != st.mainHorse && ImGuiMCP::Button("Make main horse")) makeMain = h.ref;
					// release with one more click to confirm (saddlebag items go to the player, Papyrus BS_Actions.ReleaseHorse)
					static RE::FormID s_confirmRelease = 0;
					if (s_confirmRelease != h.ref) {
						if (h.ref != st.mainHorse) ImGuiMCP::SameLine();
						if (ImGuiMCP::Button("Release from stable")) s_confirmRelease = h.ref;
					} else {
						ImGuiMCP::TextWrapped("Release this horse? Level and skill points are lost, saddlebag items go to your inventory. It stays a normal horse.");
						if (ImGuiMCP::Button("Yes, release")) { releaseRef = h.ref; s_confirmRelease = 0; }
						ImGuiMCP::SameLine();
						if (ImGuiMCP::Button("Keep it")) s_confirmRelease = 0;
					}
					ImGuiMCP::PopID();
				}
				++i;
			}
			if (makeMain) st.mainHorse = makeMain;
			if (releaseRef) {
				SKSE::GetTaskInterface()->AddTask([releaseRef] {
					auto horse = RE::TESForm::LookupByID<RE::Actor>(releaseRef);
					auto vm = BS::PapyrusVM();
					if (!horse || !vm) return;
					logger::info("menu page: release {} {:08X}", horse->GetDisplayFullName(), releaseRef);
					RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
					auto args = RE::MakeFunctionArguments(static_cast<RE::Actor*>(horse));
					vm->DispatchStaticCall("BS_Actions"sv, "ReleaseHorse"sv, args, cb);
				});
			}
		}
	}

	namespace
	{
		std::atomic<int> g_closeGen{ 0 };

		// 1.0.2: like Delicious - the horse bar preview turns off 10 s after the menu closes (time to look at the spot)
		void __stdcall OnMenuEvent(SKSEMenuFramework::Model::EventType t)
		{
			if (t == SKSEMenuFramework::Model::kOpenMenu) {
				++g_closeGen;
			} else if (t == SKSEMenuFramework::Model::kCloseMenu) {
				const int gen = ++g_closeGen;
				if (Hud::PreviewOn())
					std::thread([gen] {
						std::this_thread::sleep_for(std::chrono::seconds(10));
						if (g_closeGen.load() == gen) Hud::SetPreview(false);
					}).detach();
			}
		}
	}

	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled()) {
			logger::info("SKSE Menu Framework not installed, no menu page");
			return;
		}
		SKSEMenuFramework::SetSection("Bonded Steeds");
		SKSEMenuFramework::AddSectionItem("Stable", RenderStable);
		SKSEMenuFramework::AddSectionItem("Settings", RenderSettings);
		SKSEMenuFramework::AddEvent(OnMenuEvent, 0.0f);
	}
}
