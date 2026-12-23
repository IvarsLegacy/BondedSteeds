// 23.12.2026: UI host selection + Magelight UI adapter (see uihost.h). Adapted from DeliciousCore\src\uihost.cpp.
#include "uihost.h"

#include "MagelightUI_API.h"

namespace ML = MAGELIGHT_API;

namespace BS::UIHost
{
	namespace
	{
		const char* g_name = "none";

		std::string ExeDirU8()
		{
			wchar_t buf[MAX_PATH]{};
			GetModuleFileNameW(nullptr, buf, MAX_PATH);
			auto u = std::filesystem::path(buf).parent_path().u8string();
			return std::string(reinterpret_cast<const char*>(u.data()), u.size());
		}

		std::string ReadChoice()
		{
			char buf[32]{};
			GetPrivateProfileStringA("UI", "Host", "auto", buf, sizeof(buf), "Data\\SKSE\\Plugins\\BondedSteeds.ini");
			std::string s = buf;
			for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return s;
		}

		// Under Magelight's UI mode the keyboard and the mouse go to the page and no longer reach the game's input devices,
		// so the stable menu's input sink hears only the controller. This page script sends the same actions the sink makes
		// from keys (same key table as ui.cpp KeyboardAction): bsKey("up:1") on press, "up:0" on release (up / down repeat
		// while held), wheel = one row, right click = back. Escape is captured for the page (SetEscapeCapture) and means back,
		// as under Prisma UI. Skipped while the rename field has the focus (it handles Enter / Escape itself).
		// Installed once per page load.
		constexpr const char* kKeyShim = R"JS((function(){
if (window.__bsMlKeys) return; window.__bsMlKeys = 1;
var K = {ArrowUp:'up',KeyW:'up',ArrowDown:'down',KeyS:'down',Enter:'accept',NumpadEnter:'accept',KeyE:'accept',
Escape:'back',Backspace:'back',Tab:'back'};
function typing(t){ return t && (t.tagName==='INPUT' || t.tagName==='TEXTAREA' || t.isContentEditable); }
function send(a, p){ if (window.bsKey) window.bsKey(a + ':' + (p ? 1 : 0)); }
window.addEventListener('keydown', function(e){
  var k = K[e.code]; if (!k || typing(e.target) || e.ctrlKey || e.altKey || e.metaKey) return;
  e.preventDefault(); e.stopPropagation(); if (!e.repeat) send(k, true);
}, true);
window.addEventListener('keyup', function(e){
  var k = K[e.code]; if (!k || typing(e.target)) return;
  e.preventDefault(); e.stopPropagation(); send(k, false);
}, true);
window.addEventListener('wheel', function(e){
  if (typing(e.target)) return; e.preventDefault();
  if (e.deltaY < 0) send('wheelup', true); else if (e.deltaY > 0) send('wheeldown', true);
}, {capture:true, passive:false});
window.addEventListener('contextmenu', function(e){ e.preventDefault(); if (!typing(e.target)) send('back', true); }, true);
})();)JS";

		// ------------------------------------------------------------------------------------------- Magelight adapter
		class MagelightAdapter final : public PRISMA_UI_API::IVPrismaUI1
		{
		public:
			const ML::MagelightApi4* api = nullptr;
			ML::ModId                mod = 0;

			struct ViewState
			{
				bool                              panel = false;
				bool                              shown = false;
				bool                              releasing = false;  // our own Unfocus: the next UIModeExited is expected
				PRISMA_UI_API::JSListenerCallback close = nullptr;    // the page's close listener (name ends in "Close")
			};
			std::mutex                                lock;
			std::unordered_map<ML::ViewId, ViewState> views;
			std::atomic<ML::ViewId>                   focus{ 0 };

			bool Has(std::uint32_t packed) const { return api && api->hostVersionNumber >= packed; }

			// page listeners fire on Magelight's render thread inside a frame, where SKSE's AddTask must not be called (our
			// listeners use it): copy the argument and run the listener on the game thread through PostGameTask (0.30.1+)
			struct Post
			{
				PRISMA_UI_API::JSListenerCallback cb;
				std::string                       arg;
			};
			static void Tramp(ML::ViewId, const char* arg, void* user);
			static void EvalTramp(ML::ViewId, const char* result, const char*, void* user)
			{
				if (auto cb = reinterpret_cast<PRISMA_UI_API::JSCallback>(user)) cb(result ? result : "");
			}

			void CloseByHost(ML::ViewId v, const char* why)
			{
				PRISMA_UI_API::JSListenerCallback cb = nullptr;
				{
					std::scoped_lock l(lock);
					if (auto it = views.find(v); it != views.end()) cb = it->second.close;
				}
				logger::info("Magelight: view {} lost the UI ({}) - closing it", v, why);
				if (cb) cb("");
			}

			void OnEvent(const ML::EventData* ev)
			{
				if (!ev) return;
				const ML::ViewId v = ev->view;
				switch (ev->type) {
				case ML::Event::UIModeEntered:
					{
						std::scoped_lock l(lock);
						if (views.contains(v)) focus = v;
					}
					break;
				case ML::Event::UIModeExited:
					{
						bool expected = false, ours = false;
						{
							std::scoped_lock l(lock);
							if (auto it = views.find(v); it != views.end()) {
								ours = true;
								expected = it->second.releasing;
								it->second.releasing = false;
							}
						}
						if (!ours) break;
						if (focus == v) {
							focus = 0;
							if (!expected) CloseByHost(v, "host key / load screen");  // the page did not ask to close
						}
					}
					break;
				case ML::Event::UIModeRefused:
					if (focus == v) {
						focus = 0;
						CloseByHost(v, ev->detail && *ev->detail ? ev->detail : "refused");
					}
					break;
				case ML::Event::ViewLoadFailed:
					logger::error("Magelight: page of view {} failed to load: {}", v, ev->detail ? ev->detail : "");
					break;
				case ML::Event::ConsoleMessage:
					if (ev->x >= 2) logger::warn("Magelight page {} (line {}): {}", v, ev->y, ev->detail ? ev->detail : "");
					break;
				case ML::Event::RenderDead:
					logger::error("Magelight: the overlay turned itself off for this session - no stable menu / horse bars");
					break;
				default:
					break;
				}
			}

			static void EventThunk(const ML::EventData* ev, void* user) { static_cast<MagelightAdapter*>(user)->OnEvent(ev); }
			static void LogThunk(int level, const char* msg, void*)
			{
				if (level >= 2) logger::error("Magelight: {}", msg ? msg : "");
				else if (level == 1) logger::warn("Magelight: {}", msg ? msg : "");
			}

			bool Init(const ML::MagelightApi4* a)
			{
				api = a;
				ML::ModDesc d{};
				d.size = sizeof(d);
				d.modId = "BondedSteeds";
				d.displayName = "Bonded Steeds";
				d.modVersion = ML::PackVersion(1, 0, 1);
				d.minHostVersion = ML::PackVersion(1, 0, 0);
				d.callbackThread = ML::CallbackThread::GameThread;
				d.onEvent = &EventThunk;
				d.onLog = &LogThunk;
				d.user = this;
				d.sessionName = nullptr;
				auto r = api->RegisterMod(&d, &mod);
				if (r != ML::Result::Ok || !mod) {
					logger::warn("Magelight UI: RegisterMod refused (result {}, host {})", static_cast<int>(r), api->hostVersionNumber);
					api = nullptr;
					return false;
				}
				return true;
			}

			// ---- IVPrismaUI1
			PrismaView CreateView(const char* htmlPath, PRISMA_UI_API::OnDomReadyCallback onDomReady) noexcept override
			{
				if (!api || !htmlPath) return 0;
				std::string rel = htmlPath;
				std::string full = ExeDirU8() + "\\Data\\PrismaUI\\views\\" + rel;
				std::replace(full.begin(), full.end(), '/', '\\');
				// view name = file name without extension ("BondedSteeds/hud.html" -> "hud")
				std::string name = std::filesystem::path(rel).stem().string();
				const bool hud = name == "hud";  // horse bars: never take input, HUD layer, click-through

				ML::ViewDesc d{};
				d.size = sizeof(d);
				d.name = name.c_str();
				d.htmlPath = full.c_str();
				d.anchor = ML::Anchor::TopLeft;
				d.fullscreen = true;
				d.clickThrough = hud;
				d.startVisible = false;
				d.layer = hud ? ML::Layer::Hud : ML::Layer::Panel;
				d.uiScale = 0.0f;
				d.onDomReady = onDomReady;
				ML::ViewId out = 0;
				auto r = api->CreateViewEx(mod, &d, &out);
				if (r != ML::Result::Ok || !out) {
					const char* why = api->GetLastErrorMessage ? api->GetLastErrorMessage(mod) : "";
					logger::error("Magelight: view '{}' not created (result {}): {}", name, static_cast<int>(r), why ? why : "");
					return 0;
				}
				{
					std::scoped_lock l(lock);
					views[out].panel = !hud;
				}
				if (!hud && Has(2800)) api->SetEscapeCapture(out, true);  // Escape = back in the page, as under Prisma UI
				logger::info("Magelight: view '{}' = {} ({})", name, out, hud ? "hud" : "panel");
				return out;
			}

			void Invoke(PrismaView view, const char* script, PRISMA_UI_API::JSCallback callback) noexcept override
			{
				if (!api || !view || !script) return;
				if (callback && Has(1400)) api->EvalJS(view, script, &EvalTramp, reinterpret_cast<void*>(callback));
				else api->InvokeJS(view, script);
			}

			void InteropCall(PrismaView view, const char* fn, const char* arg) noexcept override
			{
				if (api && view && fn) api->InteropCall(view, fn, arg ? arg : "");
			}

			void RegisterJSListener(PrismaView view, const char* fn, PRISMA_UI_API::JSListenerCallback cb) noexcept override
			{
				if (!api || !view || !fn || !cb) return;
				auto r = api->RegisterJSListenerEx(view, fn, &Tramp, reinterpret_cast<void*>(cb));
				if (r != ML::Result::Ok) logger::warn("Magelight: listener '{}' not registered (result {})", fn, static_cast<int>(r));
				std::string n = fn;
				if (n.size() >= 5 && n.compare(n.size() - 5, 5, "Close") == 0) {
					std::scoped_lock l(lock);
					views[view].close = cb;
				}
			}

			bool HasFocus(PrismaView view) noexcept override { return view && focus == view; }

			bool Focus(PrismaView view, bool pauseGame, bool) noexcept override
			{
				if (!api || !view) return false;
				std::uint32_t flags = pauseGame ? ML::kUIModeFlagPause : ML::kUIModeFlagNone;
				if (Has(10100)) flags |= ML::kUIModeFlagReclaim;  // a quick close + reopen keeps the mode
				api->RaiseView(view);
				{
					std::scoped_lock l(lock);
					views[view].releasing = false;
				}
				auto r = api->RequestUIMode(view, flags);
				if (r != ML::Result::Ok) {
					const char* why = api->GetLastErrorMessage ? api->GetLastErrorMessage(mod) : "";
					logger::warn("Magelight: UI mode for view {} refused (result {}): {}", view, static_cast<int>(r), why ? why : "");
					return false;
				}
				focus = view;
				api->InvokeJS(view, kKeyShim);
				return true;
			}

			void Unfocus(PrismaView view) noexcept override
			{
				if (!api || !view || focus != view) return;
				{
					std::scoped_lock l(lock);
					views[view].releasing = true;
				}
				focus = 0;
				api->ReleaseUIMode(mod);
			}

			void Show(PrismaView view) noexcept override
			{
				if (!api || !view) return;
				{
					std::scoped_lock l(lock);
					views[view].shown = true;
				}
				api->ShowView(view, true);
			}

			void Hide(PrismaView view) noexcept override
			{
				if (!api || !view) return;
				{
					std::scoped_lock l(lock);
					views[view].shown = false;
				}
				api->ShowView(view, false);
			}

			bool IsHidden(PrismaView view) noexcept override
			{
				std::scoped_lock l(lock);
				auto it = views.find(view);
				return it == views.end() || !it->second.shown;
			}

			int  GetScrollingPixelSize(PrismaView) noexcept override { return 40; }
			void SetScrollingPixelSize(PrismaView view, int px) noexcept override
			{
				if (Has(2800) && view) api->SetScrollStep(view, px);
			}
			bool IsValid(PrismaView view) noexcept override { return api && view && api->IsViewValid(view); }
			void Destroy(PrismaView view) noexcept override
			{
				if (api && view) api->DestroyView(view);
			}
			void SetOrder(PrismaView view, int order) noexcept override
			{
				if (Has(2800) && view) api->SetViewOrder(view, static_cast<std::uint64_t>(order < 0 ? 0 : order));
			}
			int GetOrder(PrismaView view) noexcept override
			{
				std::uint64_t o = 0;
				if (Has(2800) && view) api->GetViewOrder(view, &o);
				return static_cast<int>(o);
			}
			void CreateInspectorView(PrismaView) noexcept override {}
			void SetInspectorVisibility(PrismaView view, bool visible) noexcept override
			{
				if (Has(2800) && view) api->ShowInspector(view, visible);
			}
			bool IsInspectorVisible(PrismaView view) noexcept override
			{
				bool v = false;
				if (Has(2800) && view) api->IsInspectorVisible(view, &v);
				return v;
			}
			void SetInspectorBounds(PrismaView, float, float, unsigned int, unsigned int) noexcept override {}
			bool HasAnyActiveFocus() noexcept override { return api && api->IsUIModeActive(); }
		};

		MagelightAdapter            g_ml;

		void MagelightAdapter::Tramp(ML::ViewId, const char* arg, void* user)
		{
			auto cb = reinterpret_cast<PRISMA_UI_API::JSListenerCallback>(user);
			if (!cb) return;
			auto p = new Post{ cb, arg ? arg : "" };
			if (g_ml.Has(3001) && g_ml.api->PostGameTask(
					[](void* u) {
						std::unique_ptr<Post> q(static_cast<Post*>(u));
						q->cb(q->arg.c_str());
					},
					p) == ML::Result::Ok)
				return;
			logger::warn("Magelight: PostGameTask failed - page action dropped");
			delete p;
		}
		PRISMA_UI_API::IVPrismaUI1* g_api = nullptr;
		bool                        g_done = false;
	}

	PRISMA_UI_API::IVPrismaUI1* Acquire()
	{
		if (g_done) return g_api;
		g_done = true;
		const std::string choice = ReadChoice();
		auto* prisma = static_cast<PRISMA_UI_API::IVPrismaUI1*>(PRISMA_UI_API::RequestPluginAPI(PRISMA_UI_API::InterfaceVersion::V1));
		const ML::MagelightApi4* ml = ML::RequestApi4();
		logger::info("UI host: Prisma UI {}, Magelight UI {} ({}), setting [UI] Host = {}", prisma ? "installed" : "absent",
			ml ? "installed" : "absent", ml && ml->hostVersion ? ml->hostVersion : "-", choice);

		auto useMagelight = [&]() -> bool {
			if (!ml || ml->hostVersionNumber < ML::PackVersion(1, 0, 0) || !g_ml.Init(ml)) return false;
			g_api = &g_ml;
			g_name = "Magelight UI";
			return true;
		};
		auto usePrisma = [&]() -> bool {
			if (!prisma) return false;
			g_api = prisma;
			g_name = "Prisma UI";
			return true;
		};
		// like Heartbound and Delicious in Skyrim: Magelight UI when it is installed, otherwise Prisma UI
		if (choice == "prisma") {
			if (!usePrisma()) useMagelight();
		} else {
			if (!useMagelight()) usePrisma();
		}
		logger::info("UI host: using {}", g_name);
		return g_api;
	}

	const char* Name() { return g_name; }

	bool IsMagelight() { return g_api && g_api == &g_ml; }
}
