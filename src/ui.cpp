// Bonded Steeds - Prisma UI stable menu (opened by the power Call Horse).
// Levels: horse list -> actions for that horse -> training (spend points). Input: D-pad / left stick up/down, A, B on the
// controller; W/S or arrows, E or Enter, Tab / Esc / Backspace on the keyboard (remapped Forward/Back/Activate/Tween Menu
// keys work too); mouse hover + click, wheel, right click = back. The view is focused while open so A/B do not reach the game.
// 23.12.: Prisma UI or Magelight UI (uihost.cpp). Under Magelight the page sends keyboard and mouse itself (bsKey).
// Game actions (call, saddlebags, feed) run in Papyrus (BS_Actions) through DispatchStaticCall.
#include "ui.h"
#include "PrismaUI_API.h"
#include "uihost.h"
#include "perf.h"
#include "settings.h"
#include "stable.h"
#include "companion.h"
#include "saddle.h"

namespace BS::UI
{
	namespace
	{
		PRISMA_UI_API::IVPrismaUI1* g_prisma = nullptr;
		PrismaView                  g_view = 0;
		std::atomic_bool            g_ready{ false };
		std::atomic_bool            g_open{ false };
		int                         g_mode = 0;     // 0 list, 1 actions, 2 training, 3 typing a new name, 4 find my horses
		// 1.0.4 "Find my horses" (player wish 29.12.): owned horses not in the stable, the player ticks which join
		struct Found { RE::FormID ref; std::string name, where; bool pick; };
		std::vector<Found>          g_found;
		bool                        g_skillsOnly = false;  // skills menu of one horse (quick menu "Skills..."): only page 2, Back closes
		int                         g_cursor = 0;
		RE::FormID                  g_horse = 0;   // horse of the action / training page

		enum Action { kCall, kFollow, kWait, kMain, kBags, kFeed, kTrain, kRename, kRelease, kBack, kActionCount };
		const char* kActionText[kActionCount] = { "Call to me", "Follow me", "Wait here", "Make main horse", "Open saddlebags", "Feed", "Training (spend points)", "Rename", "Release from stable", "Back" };
		bool                        g_confirmRelease = false;  // "Release from stable" chosen once: the second choice releases

		std::string Esc(const std::string& s)
		{
			std::string o;
			for (char c : s) {
				if (c == '"' || c == '\\') { o += '\\'; o += c; }
				else if (c == '\n') o += "\\n";
				else if (static_cast<unsigned char>(c) >= 0x20) o += c;
			}
			return o;
		}

		void Dispatch(const char* fn, RE::Actor* horse)
		{
			auto vm = BS::PapyrusVM();
			if (!vm || !horse) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
			auto args = RE::MakeFunctionArguments(static_cast<RE::Actor*>(horse));
			vm->DispatchStaticCall("BS_Actions"sv, fn, args, cb);
		}

		// where a found horse is: "near you" when loaded close by, else its location / cell / worldspace name
		std::string Where(RE::Actor* a)
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			if (player && a->Is3DLoaded() && a->GetWorldspace() == player->GetWorldspace() &&
				(a->GetWorldspace() || a->GetParentCell() == player->GetParentCell()) && a->GetPosition().GetDistance(player->GetPosition()) < 4000.0f)
				return "near you";
			auto named = [](const char* n) { return n && *n; };
			if (auto loc = a->GetCurrentLocation(); loc && named(loc->GetFullName())) return loc->GetFullName();
			if (auto cell = a->GetParentCell(); cell && named(cell->GetFullName())) return cell->GetFullName();
			if (auto ws = a->GetWorldspace(); ws && named(ws->GetFullName())) return ws->GetFullName();
			return "unknown place";
		}

		int RowCount()
		{
			auto& st = Stable::Get();
			if (g_mode == 0) return static_cast<int>(st.horses.size()) + 3;  // + "Add nearby horse" + "Find my horses" + Call Horse menu on/off
			if (g_mode == 4) return g_found.empty() ? 1 : static_cast<int>(g_found.size()) + 2;  // horses + take + back
			if (g_mode == 1) return kActionCount;
			if (g_mode == 3) return 0;
			return kAttrCount + 1;
		}

		// builds the page as JSON and hands it to the view (game thread)
		void Render()
		{
			if (!g_prisma || !g_view || !g_ready) return;
			Perf::Scope perf("ui.render");
			auto& st = Stable::Get();
			std::scoped_lock l(st.lock);
			std::string title = "Your Stable", subtitle, note;
			float xp = -1.0f;
			std::string rows;
			// hint: longer explanation shown in the info line under the list while the row is selected (rows stay one line)
			auto add = [&](const std::string& label, const std::string& detail, const char* cls, const std::string& hint = {}) {
				if (!rows.empty()) rows += ',';
				rows += std::format(R"({{"label":"{}","detail":"{}","cls":"{}","hint":"{}"}})", Esc(label), Esc(detail), cls, Esc(hint));
			};
			if (g_mode == 0) {
				subtitle = st.horses.empty() ? "No horses yet - stand next to your horse and choose + Add nearby horse (or hold Activate at it)." : "Choose a horse.";
				for (auto& h : st.horses) {
					auto a = ActorOf(h.ref);
					std::string state = !a ? "missing" : a->IsDead() ? "dead" : std::format("level {}", h.level);
					if (a && Companion::IsFollowing(a)) state += "  -  following";
					int fp = Stable::FreePoints(h);
					if (fp > 0) state += std::format("  -  {} point(s)", fp);
					if (HeldByOwnerMod(a)) {  // runde4: switched off by its home mod (not bought there yet) - can not come
						add(a->GetDisplayFullName(), "not available", h.ref == st.mainHorse ? "main off" : "off",
							"Its home mod keeps this horse switched off (not bought there yet?) - it can not be called.");
						continue;
					}
					add(a ? a->GetDisplayFullName() : "Horse", state, h.ref == st.mainHorse ? "main" : "");
				}
				add("+ Add nearby horse", "a horse next to you joins the stable", "add");
				add("Find my horses", "horses you own that are not here", "add",
					"Searches your game for horses you bought or tamed that are not in your stable yet. You choose which ones join.");
				if (Settings::Get().callMenu)
					add("Always call main horse", "skip this menu", "",
						"Call Horse then skips this menu and calls your main horse. Turn it on again: SKSE Menu Framework > Bonded Steeds > Settings. Skill points: hold Activate at your horse - Skills...");
				else
					add("Show menu on Call Horse", "now: main horse", "on",
						"Now Call Horse always calls your main horse. Choose this to show the stable menu on Call Horse again.");
			} else if (g_mode == 4) {
				title = "Find my horses";
				int picked = static_cast<int>(std::count_if(g_found.begin(), g_found.end(), [](const Found& f) { return f.pick; }));
				if (g_found.empty()) {
					subtitle = "No horses of yours outside the stable were found.";
					note = "Only horses the game has loaded can be found. If a horse is missing, travel to where you left it and search again - or hold Activate at it.";
					add("Back", "", "");
				} else {
					subtitle = std::format("{} horse(s) found - choose one to tick or untick it.", g_found.size());
					for (auto& f : g_found)
						add(std::format("{}  {}", f.pick ? "[x]" : "[  ]", f.name), f.where, f.pick ? "on" : "");
					add(std::format("Take {} horse(s) into the stable", picked), picked ? "they join with level 1" : "nothing ticked", picked ? "add" : "add off",
						"Horses that are far away stay where they are. Call them with Call Horse or go to them.");
					add("Back", "", "");
				}
			} else {
				Horse* h = st.FindByRef(g_horse);
				auto a = h ? ActorOf(h->ref) : nullptr;
				if (!h) { g_mode = 0; g_cursor = 0; return; }
				title = a ? a->GetDisplayFullName() : "Horse";
				if (g_skillsOnly) title += "  -  Skills";
				subtitle = std::format("Level {} of {}  -  {} free point(s)  -  saddlebags {:.0f}", h->level, kMaxLevel, Stable::FreePoints(*h), Stable::BagCapacity(*h));
				if (h->level < kMaxLevel) xp = h->xp / Stable::XPNeeded(h->level);
				bool following = a && Companion::IsFollowing(a);
				if (g_skillsOnly) subtitle = std::format("Level {} of {}  -  {} free point(s)", h->level, kMaxLevel, Stable::FreePoints(*h));
				else subtitle += following ? "  -  following you" : "  -  not following";
				if (g_mode == 1) {
					for (int i = 0; i < kActionCount; ++i) {
						const char* cls = "";
						std::string detail;
						if (i == kMain && h->ref == st.mainHorse) { cls = "off"; detail = "already"; }
						if (i == kFollow) { detail = following ? "now: following you" : "walks after you"; if (following) cls = "on"; }
						if (i == kWait) { detail = following ? "stays where it is" : "now: staying"; if (!following) cls = "on"; }
						if (i == kTrain) detail = Stable::FreePoints(*h) > 0 ? std::format("{} free point(s)", Stable::FreePoints(*h)) : "no free points";
						if (i == kRelease) {
							if (g_confirmRelease) {
								add("Really release? Choose again", "it leaves your stable", "on",
									"Level, skill points and the main-horse mark are lost. Saddlebag items go to your inventory. It stays a normal horse in the world. Any other row: keep it.");
								continue;
							}
							add(kActionText[i], "it leaves your stable", "", "Asks once more. Saddlebag items go to your inventory; level and skills are lost.");
							continue;
						}
						add(kActionText[i], detail, cls);
					}
				} else {
					if (Stable::FreePoints(*h) <= 0) {
						note = h->level >= kMaxLevel ? "All points are spent - this horse is fully trained."
						                              : std::format("No free points to spend. Every level gives 1 point (and every 5th level 1 more): ride or feed your horse - the next point comes with level {}.", h->level + 1);
					}
					for (int i = 0; i < kAttrCount; ++i) {
						bool can = Stable::FreePoints(*h) > 0 && h->points[i] < Info(i).maxPoints;
						add(std::format("{}  {}/{}", Info(i).name, h->points[i], Info(i).maxPoints), Info(i).text, can ? "" : "off");
					}
					add(g_skillsOnly ? "Close" : "Back", "", "");
				}
			}
			int n = RowCount();
			g_cursor = n > 0 ? std::clamp(g_cursor, 0, n - 1) : 0;
			std::string js = std::format(R"(render({{"title":"{}","subtitle":"{}","note":"{}","xp":{:.3f},"rows":[{}]}},{});)", Esc(title), Esc(subtitle), Esc(note), xp, rows, g_cursor);
			g_prisma->Invoke(g_view, js.c_str());
		}

		void Close()
		{
			if (!g_open.exchange(false)) return;
			Saddle::SwallowActivate();  // the release of the key that closed the menu must not activate something in the world
			if (g_prisma && g_view) {
				g_prisma->Invoke(g_view, "releaseAll();");  // a held up/down must not keep repeating in the hidden page
				g_prisma->Unfocus(g_view);
				g_prisma->Hide(g_view);
			}
		}

		void Back()
		{
			g_confirmRelease = false;
			if (g_skillsOnly) { Close(); return; }  // the skills menu has no other pages
			if (g_mode == 2) { g_mode = 1; g_cursor = kTrain; }
			else if (g_mode == 4) { g_mode = 0; g_cursor = static_cast<int>(Stable::Get().horses.size()) + 1; g_found.clear(); }
			else if (g_mode == 1) { g_mode = 0; g_cursor = 0; }
			else { Close(); return; }
			Render();
		}

		void Accept()
		{
			Perf::Scope perf("ui.accept");
			auto& st = Stable::Get();
			if (g_mode == 0) {
				std::scoped_lock l(st.lock);
				if (g_cursor == static_cast<int>(st.horses.size())) {  // Add nearby horse
					if (auto a = st.NearestForeignHorse(800.0f); a && st.Add(a, false)) {
						if (auto h = st.Find(a)) st.Apply(*h);
						RE::DebugNotification(std::format("{} joins your stable.", a->GetDisplayFullName()).c_str());
						g_cursor = static_cast<int>(st.horses.size()) - 1;
					} else {
						RE::DebugNotification("There is no horse next to you that is not in your stable yet.");
					}
				} else if (g_cursor == static_cast<int>(st.horses.size()) + 1) {  // Find my horses
					g_found.clear();
					for (auto a : st.OwnedNotInStable())
						g_found.push_back({ a->GetFormID(), a->GetDisplayFullName(), Where(a), true });
					std::sort(g_found.begin(), g_found.end(), [](const Found& x, const Found& y) { return x.name < y.name; });
					logger::info("stable menu: find my horses - {} owned horse(s) outside the stable", g_found.size());
					for (auto& f : g_found) logger::info("  found {} {:08X} ({})", f.name, f.ref, f.where);
					g_mode = 4; g_cursor = 0;
				} else if (g_cursor == static_cast<int>(st.horses.size()) + 2) {  // Call Horse menu on/off (toggle)
					auto& s = Settings::Get();
					s.callMenu = !s.callMenu;
					s.Save();
					logger::info("Call Horse: menu turned {} in the stable menu", s.callMenu ? "on" : "off (always the main horse)");
					if (s.callMenu) {
						RE::DebugNotification("Call Horse shows the stable menu again.");
					} else {
						auto main = ActorOf(st.mainHorse);
						RE::DebugNotification(main ? std::format("Call Horse now always calls {}. Menu back on: SKSE Menu Framework.", main->GetDisplayFullName()).c_str()
						                           : "Call Horse now always calls your main horse. Menu back on: SKSE Menu Framework.");
					}
				} else {
					if (g_cursor < 0 || g_cursor >= static_cast<int>(st.horses.size())) return;
					g_horse = st.horses[g_cursor].ref;
					g_mode = 1; g_cursor = 0;
				}
			} else if (g_mode == 4) {
				const int n = static_cast<int>(g_found.size());
				if (g_cursor < n) {
					g_found[g_cursor].pick = !g_found[g_cursor].pick;
				} else if (g_cursor == n && n > 0) {  // take the ticked horses
					int added = 0;
					std::string first;
					{
						std::scoped_lock l(st.lock);
						for (auto& f : g_found) {
							auto a = f.pick ? ActorOf(f.ref) : nullptr;
							if (!a || a->IsDead() || st.Find(a) || !st.Add(a, false)) continue;
							if (auto h = st.Find(a)) st.Apply(*h);
							if (!added) first = f.name;
							++added;
							logger::info("stable menu: find my horses - {} {:08X} joins the stable", f.name, f.ref);
						}
					}
					if (added == 1) RE::DebugNotification(std::format("{} joins your stable.", first).c_str());
					else if (added > 1) RE::DebugNotification(std::format("{} horses join your stable.", added).c_str());
					else { RE::DebugNotification("No horse ticked."); Render(); return; }
					g_found.clear();
					g_mode = 0; g_cursor = 0;
				} else {
					Back(); return;
				}
			} else if (g_mode == 1) {
				auto horse = ActorOf(g_horse);
				if (g_cursor != kRelease) g_confirmRelease = false;
				switch (g_cursor) {
				case kCall: {
					auto& stc = Stable::Get();
					std::scoped_lock lc(stc.lock);
					auto hc = stc.FindByRef(g_horse);
					logger::info("Call Horse: menu calls {} {:08X} level {}{}", horse ? horse->GetDisplayFullName() : "missing horse", g_horse, hc ? hc->level : 0,
						g_horse == stc.mainHorse ? " (main horse)" : "");
				}
					Close(); Dispatch("CallHorse", horse); return;
				case kFollow: Dispatch("Follow", horse); return;  // Papyrus refreshes the menu
				case kWait: Dispatch("Wait", horse); return;
				case kMain: {
					std::scoped_lock l(st.lock);
					st.mainHorse = g_horse;
					break;
				}
				case kBags: Close(); Dispatch("OpenSaddlebags", horse); return;
				case kFeed: Dispatch("Feed", horse); break;
				case kTrain: g_mode = 2; g_cursor = 0; break;
				case kRename:
					if (horse) {
						g_mode = 3;
						g_prisma->Invoke(g_view, std::format(R"(askName("{}");)", Esc(horse->GetDisplayFullName())).c_str());
					}
					return;
				case kRelease:
					if (!g_confirmRelease) { g_confirmRelease = true; break; }
					g_confirmRelease = false;
					logger::info("stable menu: release {} {:08X}", horse ? horse->GetDisplayFullName() : "missing horse", g_horse);
					g_mode = 0; g_cursor = 0;
					Dispatch("ReleaseHorse", horse);  // Papyrus empties the saddlebag, removes it and refreshes the menu
					break;
				default: Back(); return;
				}
			} else {
				if (g_cursor >= kAttrCount) { Back(); return; }
				std::scoped_lock l(st.lock);
				if (auto h = st.FindByRef(g_horse)) st.Spend(*h, g_cursor);
			}
			Render();
		}

		void Move(int d)
		{
			int n = RowCount();
			if (n <= 0) return;
			g_cursor = (g_cursor + d + n) % n;
			if (g_confirmRelease) { g_confirmRelease = false; Render(); return; }
			if (g_prisma && g_view) g_prisma->Invoke(g_view, std::format("setCursor({});", g_cursor).c_str());
		}

		// keyboard keys bound to a user event (remapped keys included): gameplay and menu bindings
		bool Bound(std::uint32_t code, std::initializer_list<std::string_view> events)
		{
			auto map = RE::ControlMap::GetSingleton();
			if (!map) return false;
			for (auto ev : events) {
				for (auto ctx : { RE::UserEvents::INPUT_CONTEXT_ID::kGameplay, RE::UserEvents::INPUT_CONTEXT_ID::kMenuMode }) {
					auto k = map->GetMappedKey(ev, RE::INPUT_DEVICE::kKeyboard, ctx);
					if (k != RE::ControlMap::kInvalid && k != 0xFFFFFFFF && k == code) return true;
				}
			}
			return false;
		}

		// keyboard: 1 up, 2 down, 3 accept, 4 back (default keys + whatever Forward/Back/Activate/Tween Menu are bound to)
		int KeyboardAction(std::uint32_t code)
		{
			if (code == 200 || code == 17 || Bound(code, { "Forward"sv, "Up"sv })) return 1;            // Up arrow, W
			if (code == 208 || code == 31 || Bound(code, { "Back"sv, "Down"sv })) return 2;             // Down arrow, S
			if (code == 28 || code == 156 || code == 18 || Bound(code, { "Activate"sv, "Accept"sv })) return 3;  // Enter, E
			if (code == 1 || code == 14 || code == 15 || Bound(code, { "Tween Menu"sv, "Cancel"sv })) return 4;  // Esc, Backspace, Tab
			return 0;
		}

		// 10.12. holdrepeat: holding up/down repeats (page timers: first step here at once, then after 260 ms every 55 ms
		// the page calls bsMove; the release stops it). key: which source holds it ("pad"/"kb"/"stick"), dir -1 up / +1 down
		void Hold(const char* key, int dir, bool pressed)
		{
			std::string js = std::format(R"(hold("{}",{},{});)", key, dir, pressed ? "true" : "false");
			SKSE::GetTaskInterface()->AddTask([js] { if (g_prisma && g_view) g_prisma->Invoke(g_view, js.c_str()); });
		}

		// input while the menu is open (event sinks get raw input even while a menu has the focus)
		class Input : public RE::BSTEventSink<RE::InputEvent*>
		{
			int stickDir = 0;  // left stick: 1 up, 2 down (held direction; the page repeats while it stays)

		public:
			RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* ev, RE::BSTEventSource<RE::InputEvent*>*) override
			{
				if (!g_open || !ev) { stickDir = 0; return RE::BSEventNotifyControl::kContinue; }
				Perf::Scope perf("ui.input");  // only while the stable menu is open
				for (auto e = *ev; e; e = e->next) {
					if (auto t = e->AsThumbstickEvent(); t && g_mode != 3 && t->GetIDCode() == 0x0B) {  // left stick up / down
						int dir = t->yValue > 0.6f ? 1 : t->yValue < -0.6f ? 2 : 0;
						if (!dir && std::abs(t->yValue) >= 0.3f) dir = stickDir;  // between the thresholds: keep the held direction
						if (dir != stickDir) {
							if (stickDir) Hold("stick", stickDir == 1 ? -1 : 1, false);
							stickDir = dir;
							if (dir) {
								SKSE::GetTaskInterface()->AddTask([dir] { Move(dir == 1 ? -1 : 1); });
								Hold("stick", dir == 1 ? -1 : 1, true);
							}
						}
						continue;
					}
					auto b = e->AsButtonEvent();
					if (!b) continue;
					if (UIHost::IsMagelight() && b->GetDevice() != RE::INPUT_DEVICE::kGamepad) continue;  // the page sends them (bsKey)
					// release of a held up/down key / D-pad direction: stop the repeat (confirm / back never repeat)
					if (b->IsUp() && g_mode != 3) {
						auto c = b->GetIDCode();
						int a = 0;
						if (b->GetDevice() == RE::INPUT_DEVICE::kKeyboard) a = KeyboardAction(c);
						else if (b->GetDevice() == RE::INPUT_DEVICE::kGamepad) a = c == 0x0001 ? 1 : c == 0x0002 ? 2 : 0;
						if (a == 1 || a == 2) Hold(b->GetDevice() == RE::INPUT_DEVICE::kKeyboard ? "kb" : "pad", a == 1 ? -1 : 1, false);
						continue;
					}
					if (!b->IsDown()) continue;
					auto code = b->GetIDCode();
					if (g_mode == 3) {  // typing: letters go to the text field; Enter / A save, Esc / B cancel
						bool pad = b->GetDevice() == RE::INPUT_DEVICE::kGamepad, kb = b->GetDevice() == RE::INPUT_DEVICE::kKeyboard;
						bool ok = (pad && code == 0x1000) || (kb && (code == 28 || code == 156));
						bool cancel = (pad && code == 0x2000) || (kb && code == 1);
						if (ok || cancel) {
							SKSE::GetTaskInterface()->AddTask([ok] { if (g_prisma && g_view) g_prisma->Invoke(g_view, ok ? "submitName();" : "cancelName();"); });
						}
						continue;
					}
					int act = 0;  // 1 up, 2 down, 3 accept, 4 back
					if (b->GetDevice() == RE::INPUT_DEVICE::kKeyboard) {
						act = KeyboardAction(code);
					} else if (b->GetDevice() == RE::INPUT_DEVICE::kMouse) {  // left click / hover are handled by the page
						if (code == RE::BSWin32MouseDevice::Key::kWheelUp) act = 1;
						else if (code == RE::BSWin32MouseDevice::Key::kWheelDown) act = 2;
						else if (code == RE::BSWin32MouseDevice::Key::kRightButton) act = 4;
					} else if (b->GetDevice() == RE::INPUT_DEVICE::kGamepad) {
						if (code == 0x0001) act = 1;       // D-pad up
						else if (code == 0x0002) act = 2;  // D-pad down
						else if (code == 0x1000) act = 3;  // A
						else if (code == 0x2000) act = 4;  // B
					}
					// keyboard / D-pad up and down start the repeat (mouse wheel stays one step per notch)
					if ((act == 1 || act == 2) && b->GetDevice() != RE::INPUT_DEVICE::kMouse)
						Hold(b->GetDevice() == RE::INPUT_DEVICE::kKeyboard ? "kb" : "pad", act == 1 ? -1 : 1, true);
					if (act) SKSE::GetTaskInterface()->AddTask([act] {
						if (act == 1) Move(-1);
						else if (act == 2) Move(1);
						else if (act == 3) Accept();
						else Back();
					});
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		void OnDomReady(PrismaView v)
		{
			if (g_prisma) g_prisma->Hide(v);
			g_ready = true;
			logger::info("stable menu view ready");
		}

		void OnClick(const char* arg)
		{
			int i = arg ? std::atoi(arg) : -1;
			SKSE::GetTaskInterface()->AddTask([i] { if (i >= 0) { g_cursor = i; Accept(); } });
		}
		// new name typed in the view (empty = cancelled)
		void OnRename(const char* arg)
		{
			std::string name = arg ? arg : "";
			while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.pop_back();
			while (!name.empty() && std::isspace(static_cast<unsigned char>(name.front()))) name.erase(name.begin());
			if (name.size() > 40) name.resize(40);
			SKSE::GetTaskInterface()->AddTask([name] {
				if (g_mode != 3) return;
				if (auto horse = ActorOf(g_horse); horse && !name.empty() && name != horse->GetDisplayFullName()) {
					horse->SetDisplayName(name.c_str(), true);
					RE::DebugNotification(std::format("Your horse is now called {}.", name).c_str());
				}
				g_mode = 1;
				g_cursor = kRename;
				Render();
			});
		}

		// repeat step of a held up/down (page timer): "-1" / "1"
		void OnMove(const char* arg)
		{
			int d = arg ? std::atoi(arg) : 0;
			SKSE::GetTaskInterface()->AddTask([d] { if (g_open && g_mode != 3 && (d == -1 || d == 1)) Move(d); });
		}

		// Magelight UI: keys / wheel / right click from the page ("up:1" pressed, "up:0" released; see uihost.cpp)
		void OnKey(const char* arg)
		{
			std::string s = arg ? arg : "";
			auto c = s.find(':');
			if (c == std::string::npos) return;
			const std::string act = s.substr(0, c);
			const bool pressed = s.substr(c + 1) == "1";
			if (act == "up" || act == "down") {
				const int d = act == "up" ? -1 : 1;
				Hold("kb", d, pressed);
				if (pressed) SKSE::GetTaskInterface()->AddTask([d] { if (g_open && g_mode != 3) Move(d); });
				return;
			}
			if (!pressed) return;
			SKSE::GetTaskInterface()->AddTask([act] {
				if (!g_open || g_mode == 3) return;
				if (act == "wheelup") Move(-1);
				else if (act == "wheeldown") Move(1);
				else if (act == "accept") Accept();
				else if (act == "back") Back();
			});
		}

		// Magelight UI ended the UI mode itself (its toggle key, a load screen): close like our own close
		void OnClose(const char*)
		{
			SKSE::GetTaskInterface()->AddTask([] { Close(); });
		}

		void OnHover(const char* arg)
		{
			int i = arg ? std::atoi(arg) : -1;
			SKSE::GetTaskInterface()->AddTask([i] { if (i >= 0 && i != g_cursor) { g_cursor = i; Move(0); } });
		}
	}

	void Init()
	{
		g_prisma = UIHost::Acquire();
		if (!g_prisma) {
			logger::info("neither Prisma UI nor Magelight UI installed - the power uses the simple menus");
			return;
		}
		g_view = g_prisma->CreateView("BondedSteeds/menu.html", OnDomReady);
		g_prisma->Hide(g_view);  // never visible before the power opens it (the page itself also starts hidden)
		g_prisma->RegisterJSListener(g_view, "bsClick", OnClick);
		g_prisma->RegisterJSListener(g_view, "bsHover", OnHover);
		g_prisma->RegisterJSListener(g_view, "bsMove", OnMove);
		g_prisma->RegisterJSListener(g_view, "bsRename", OnRename);
		g_prisma->RegisterJSListener(g_view, "bsKey", OnKey);
		g_prisma->RegisterJSListener(g_view, "bsClose", OnClose);
		logger::info("stable menu runs on {}", UIHost::Name());
		static Input input;
		if (auto mgr = RE::BSInputDeviceManager::GetSingleton()) mgr->AddEventSink(&input);
	}

	bool IsOpen() { return g_open; }

	bool Available() { return g_prisma && g_view && g_ready; }

	void Refresh()
	{
		if (g_open) SKSE::GetTaskInterface()->AddTask([] { Render(); });
	}

	// horse == 0: horse list (cursor on the main horse); otherwise the action page of that stable horse, cursor on Training
	// when it has free points (Back leads to the full list)
	static bool OpenAt(RE::FormID horse, bool skillsOnly = false)
	{
		if (!Available()) return false;
		SKSE::GetTaskInterface()->AddTask([horse, skillsOnly] {
			g_mode = 0; g_cursor = 0;
			g_skillsOnly = false;
			{
				auto& st = Stable::Get();
				std::scoped_lock l(st.lock);
				st.ResolveMain("menu");  // the cursor starts on a valid main horse
				for (size_t i = 0; i < st.horses.size(); ++i)
					if (st.horses[i].ref == st.mainHorse) g_cursor = static_cast<int>(i);
				if (auto h = horse ? st.FindByRef(horse) : nullptr) {
					g_horse = horse;
					g_mode = 1;
					g_cursor = Stable::FreePoints(*h) > 0 ? kTrain : 0;
					if (skillsOnly) {  // skills menu: only the skill points of this horse
						g_skillsOnly = true;
						g_mode = 2;
						g_cursor = 0;
					}
					logger::info("{} opened at the horse {:08X} (quick menu), {} free point(s)", skillsOnly ? "skills menu" : "stable menu", horse, Stable::FreePoints(*h));
				} else if (skillsOnly) {
					return;  // not a stable horse: no skills menu
				}
			}
			g_prisma->Invoke(g_view, "releaseAll();");
			Render();
			g_prisma->Show(g_view);
			if (!g_prisma->Focus(g_view, true) && UIHost::IsMagelight()) {  // Magelight UI: another page holds the UI
				g_prisma->Hide(g_view);
				RE::DebugNotification("Another menu is open - close it first.");
				return;
			}
			g_open = true;
			g_confirmRelease = false;
		});
		return true;
	}

	bool Open() { return OpenAt(0); }

	bool OpenFor(RE::Actor* horse) { return OpenAt(horse ? horse->GetFormID() : 0); }

	bool OpenSkills(RE::Actor* horse)
	{
		if (!horse) return false;
		{
			auto& st = Stable::Get();
			std::scoped_lock l(st.lock);
			if (!st.Find(horse)) return false;
		}
		return OpenAt(horse->GetFormID(), true);
	}
}
