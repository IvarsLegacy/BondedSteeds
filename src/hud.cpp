// Bonded Steeds - HUD widget: health and stamina bars of the ridden horse (runde4, 11.12.2026).
// The vanilla HUD shows no horse health at all and the user missed the horse stamina while riding (unicorn and normal
// horses). A second Prisma view (BondedSteeds/hud.html, never focused, so it takes no input) shows both bars at the bottom
// of the screen while the player sits on any mount. Cheap: no own timer - the existing riding check (trample.cpp, 4 Hz,
// 20 Hz on a stable horse) calls Update(); the page is only touched when a value changed by at least 0.5 % (max 5 per
// second) or the visibility changes. Hidden while the game is paused (menus), in dialogue, during loading, with the HUD
// switched off and while the stable menu is open. Setting [HUD] HorseBars (SKSE Menu Framework: Bonded Steeds > Settings).
#include "hud.h"
#include "PrismaUI_API.h"
#include "uihost.h"
#include "perf.h"
#include "settings.h"
#include "ui.h"


namespace BS::Hud
{
	namespace
	{
		PRISMA_UI_API::IVPrismaUI1* g_prisma = nullptr;
		PrismaView                  g_view = 0;
		std::atomic_bool            g_ready{ false };
		bool                        g_shown = false;
		RE::FormID                  g_mount = 0;
		int                         g_hp = -1, g_st = -1;  // last sent fill in 1/200 steps
		std::string                 g_label;
		std::chrono::steady_clock::time_point g_last{};

		std::string Esc(const std::string& s)
		{
			std::string o;
			for (char c : s) {
				if (c == '"' || c == '\\') { o += '\\'; o += c; }
				else if (static_cast<unsigned char>(c) >= 0x20) o += c;
			}
			return o;
		}

		bool Allowed()
		{
			if (!Settings::Get().hudBars || UI::IsOpen()) return false;
			auto ui = RE::UI::GetSingleton();
			if (!ui || ui->GameIsPaused() || !ui->IsShowingMenus()) return false;
			for (auto m : { RE::DialogueMenu::MENU_NAME, RE::LoadingMenu::MENU_NAME, RE::Console::MENU_NAME, RE::MapMenu::MENU_NAME,
				     RE::RaceSexMenu::MENU_NAME, RE::FaderMenu::MENU_NAME })
				if (ui->IsMenuOpen(m)) return false;
			return true;
		}

		std::atomic_bool g_preview{ false };  // 1.0.2: preview / move mode (like Delicious): bars stay visible, also in menus

		bool Previewing() { return g_preview; }

		void ApplyLayout()
		{
			if (!g_prisma || !g_view) return;
			const auto& s = Settings::Get();
			g_prisma->Invoke(g_view, std::format("layout({:.1f},{:.1f},{:.2f});", s.hudX, s.hudY, s.hudScale).c_str());
		}

		void Hide()
		{
			if (!g_shown || Previewing()) return;
			g_shown = false;
			if (g_prisma && g_view) g_prisma->Hide(g_view);
		}

		void DoUpdate(RE::Actor* mount, bool force)
		{
			if (!g_ready || !g_prisma || !g_view) return;
			if (!mount || mount->IsDead() || !mount->Is3DLoaded() || !Allowed()) {
				Hide();
				g_mount = 0;
				return;
			}
			const auto now = std::chrono::steady_clock::now();
			if (!force && g_shown && mount->GetFormID() == g_mount && now - g_last < std::chrono::milliseconds(200)) return;
			g_last = now;
			Perf::Scope perf("hud.update");
			auto avo = mount->AsActorValueOwner();
			auto bar = [&](RE::ActorValue av, float& cur, float& max) {
				cur = avo->GetActorValue(av);
				max = avo->GetPermanentActorValue(av) + mount->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, av);
				if (max < 1.0f) max = (std::max)(cur, 1.0f);
				return static_cast<int>(std::clamp(cur / max, 0.0f, 1.0f) * 200.0f + 0.5f);
			};
			float hc, hm, sc, sm;
			const int hp = bar(RE::ActorValue::kHealth, hc, hm);
			const int st = bar(RE::ActorValue::kStamina, sc, sm);
			std::string label = mount->GetDisplayFullName() ? mount->GetDisplayFullName() : "";
			if (force || mount->GetFormID() != g_mount || hp != g_hp || st != g_st || label != g_label) {
				g_mount = mount->GetFormID();
				g_hp = hp;
				g_st = st;
				g_label = label;
				std::string js = std::format(R"(set({{"name":"{}","hp":{:.3f},"st":{:.3f},"hpText":"{:.0f} / {:.0f}","stText":"{:.0f} / {:.0f}"}});)",
					Esc(label), hp / 200.0f, st / 200.0f, (std::max)(hc, 0.0f), hm, (std::max)(sc, 0.0f), sm);
				g_prisma->Invoke(g_view, js.c_str());
			}
			if (!g_shown) {
				g_shown = true;
				g_prisma->Show(g_view);
			}
		}

		RE::Actor* CurrentMount()
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			RE::NiPointer<RE::Actor> m;
			if (!player || !player->GetMount(m) || !m) return nullptr;
			return m.get();  // the mount stays referenced by the player while ridden
		}

		// a menu opened / closed: hide or show right away (instead of waiting for the next riding check)
		class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (e && g_ready && (g_shown || g_mount) && e->menuName != RE::HUDMenu::MENU_NAME && e->menuName != RE::CursorMenu::MENU_NAME)
					Refresh();
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		void OnDomReady(PrismaView v)
		{
			if (g_prisma) g_prisma->Hide(v);
			g_ready = true;
			ApplyLayout();
			logger::info("horse HUD view ready");
		}
	}

	void Init()
	{
		g_prisma = UIHost::Acquire();  // Prisma UI or Magelight UI (uihost.cpp)
		if (!g_prisma) {
			logger::info("neither Prisma UI nor Magelight UI installed - no horse health / stamina bars");
			return;
		}
		g_view = g_prisma->CreateView("BondedSteeds/hud.html", OnDomReady);
		g_prisma->Hide(g_view);
		static MenuSink sink;
		if (auto ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
	}

	void Update(RE::Actor* mount)
	{
		if (!g_ready) return;
		if (!mount && !g_shown && !g_mount) return;  // on foot: nothing to do
		DoUpdate(mount, false);
	}

	// 1.0.2: menus open and close in bursts (dialogue, combat messages) - one queued refresh at a time, not one per event
	static std::atomic_bool g_refreshQueued{ false };

	void Preview()
	{
		if (!g_ready || !g_preview) return;
		// a dragged slider calls this every frame: at most every 100 ms; the last value is applied when the slider is let go
		static std::chrono::steady_clock::time_point last{};
		const auto now = std::chrono::steady_clock::now();
		if (now - last < std::chrono::milliseconds(100)) return;
		last = now;
		SKSE::GetTaskInterface()->AddTask([] {
			if (!g_prisma || !g_view || !g_preview) return;
			ApplyLayout();
			if (!g_shown) {
				// not riding (or the game is paused by the settings menu): sample values so there is something to see
				g_prisma->Invoke(g_view, R"(set({"name":"Your horse","hp":0.8,"st":0.55,"hpText":"240 / 300","stText":"110 / 200"});)");
				g_shown = true;
				g_mount = 0;
				g_prisma->Show(g_view);
			}
		});
	}

	bool PreviewOn() { return g_preview; }

	void SetPreview(bool on)
	{
		if (g_preview.exchange(on) == on) return;
		logger::info("horse HUD preview {}", on ? "on" : "off");
		if (on) Preview();
		else Refresh();  // the normal rules decide again (hides it on foot / while paused)
	}

	void Refresh()
	{
		if (!g_ready || g_refreshQueued.exchange(true)) return;
		SKSE::GetTaskInterface()->AddTask([] {
			g_refreshQueued = false;
			ApplyLayout();
			DoUpdate(CurrentMount(), true);
		});
	}
}
