// Bonded Steeds - horse stable with levels, saddlebags and the Call Horse power (SKSE part).
#include "menu.h"
#include "papyrus.h"
#include "settings.h"
#include "stable.h"
#include "tracker.h"
#include "trample.h"
#include "companion.h"
#include "saddle.h"
#include "ui.h"
#include "hud.h"
#include "ride.h"
#include <spdlog/sinks/basic_file_sink.h>

namespace
{
	void SetupLog()
	{
		auto path = SKSE::log::log_directory();
		if (!path) return;
		*path /= "BondedSteeds.log";
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
		auto log = std::make_shared<spdlog::logger>("BondedSteeds", sink);
		log->set_pattern("[%H:%M:%S] [%l] %v");
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(log);
	}

	// the lesser power Call Horse (BondedSteeds.esp 0x800) belongs to every player
	void GivePower()
	{
		auto dh = RE::TESDataHandler::GetSingleton();
		auto spell = dh ? dh->LookupForm<RE::SpellItem>(0x800, "BondedSteeds.esp") : nullptr;
		auto player = RE::PlayerCharacter::GetSingleton();
		if (spell && player && !player->HasSpell(spell)) {
			player->AddSpell(spell);
			logger::info("Call Horse power added");
		}
		// Star Unicorns runs through the stable now: its own power Call Unicorn (0x81F) is taken away in old saves
		auto su = dh ? dh->LookupForm<RE::SpellItem>(0x81F, "starunicorns.esp") : nullptr;
		if (su && player && player->HasSpell(su)) {
			player->RemoveSpell(su);
			logger::info("Star Unicorns power Call Unicorn removed (unicorns are called with Call Horse)");
		}
	}

	// Call Horse must never cost magicka. Up to 10.12. the ESP record had no "manual cost" flag, so the game computed a
	// cost from the copied vanilla effect (base cost 150) -> "not enough magicka". The ESP is fixed now; this is the
	// safety net for an older ESP still being loaded (or another plugin overriding the records): cost forced to 0.
	void MakePowerFree()
	{
		auto dh = RE::TESDataHandler::GetSingleton();
		auto spell = dh ? dh->LookupForm<RE::SpellItem>(0x800, "BondedSteeds.esp") : nullptr;
		if (!spell) return;
		spell->data.costOverride = 0;
		spell->data.flags.set(RE::SpellItem::SpellFlag::kCostOverride);
		for (auto e : spell->effects) {
			if (!e) continue;
			e->cost = 0.0f;
			if (e->baseEffect) e->baseEffect->data.baseCost = 0.0f;
		}
		logger::info("Call Horse: cost forced to 0 (spell type {}, cast type {})", static_cast<int>(spell->data.spellType), static_cast<int>(spell->data.castingType));
	}

	// diagnosis: other "Call ..." spells the character still knows (old plugin states, other horse mods)
	void LogCallSpells()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player) return;
		for (auto s : player->GetActorRuntimeData().addedSpells) {
			if (!s) continue;
			std::string name = s->GetFullName() ? s->GetFullName() : "";
			if (name.find("Call") == std::string::npos) continue;
			auto file = s->GetFile(0);
			logger::info("player knows '{}' {:08X} ({}), cost {}", name, s->GetFormID(), file ? file->GetFilename() : "?"sv,
				s->CalculateMagickaCost(player));
		}
	}

	// after every load: a save without Bonded Steeds data (made before the stable existed, or never saved after the horses
	// were taken in) starts with an EMPTY stable - then the first horse that joined (Star Unicorns, a ridden or "+ Add
	// nearby" horse, level 1) became main and Call Horse brought it instead of the old horses (bug 10.12.). Now the own
	// horses are taken in again right away and the main horse is checked once.
	// runde4b (user decision 11.12.): no automatic import any more - a save without stable data starts with an empty
	// stable; the player adds his horses himself. Only the main horse is checked, and unused entries an older automatic
	// import took in although their home mod keeps them switched off (Torvi / Smoca type) are removed again.
	void CheckStable(bool newGame)
	{
		auto& st = BS::Stable::Get();
		std::scoped_lock l(st.lock);
		if (!st.loadedRecord && !newGame)
			logger::info("stable: this save has no Bonded Steeds data - empty stable (horses join only when the player adds them)");
		st.PruneUnavailable();
		auto main = st.ResolveMain("game loaded");
		auto h = main ? st.Find(main) : nullptr;
		logger::info("stable: {} horse(s), main horse {} {:08X} level {}", st.horses.size(), main ? main->GetDisplayFullName() : "none",
			main ? main->GetFormID() : 0, h ? h->level : 0);
	}

	void OnMessage(SKSE::MessagingInterface::Message* m)
	{
		switch (m->type) {
		case SKSE::MessagingInterface::kDataLoaded:
			MakePowerFree();
			BS::Menu::Register();
			BS::RegisterEvents();
			BS::Companion::Start();
			BS::Ride::Install();
			BS::UI::Init();
			BS::Hud::Init();
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			GivePower();
			LogCallSpells();
			CheckStable(m->type == SKSE::MessagingInterface::kNewGame);
			BS::Ride::OnGameLoaded();             // loaded while sitting on a horse: start the riding checks
			BS::Companion::RequestProtect(3000);  // once the game has settled
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
	SKSE::Init(skse);
	SetupLog();
	BS::Settings::Get().Load();
	logger::info("Bonded Steeds loaded");
	SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
	SKSE::GetPapyrusInterface()->Register(BS::Papyrus::Register);
	BS::Saddle::Install();
	auto s = SKSE::GetSerializationInterface();
	s->SetUniqueID('BDST');
	s->SetSaveCallback([](SKSE::SerializationInterface* i) { BS::Stable::Get().Save(i); });
	s->SetLoadCallback([](SKSE::SerializationInterface* i) {
		std::uint32_t type, version, length;
		while (i->GetNextRecordInfo(type, version, length)) {
			if (type == 'STBL') BS::Stable::Get().Load(i, version, length);
		}
	});
	s->SetRevertCallback([](SKSE::SerializationInterface*) { BS::Stable::Get().Revert(); });
	return true;
}
