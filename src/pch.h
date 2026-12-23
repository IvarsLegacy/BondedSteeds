#pragma once

#pragma warning(push)
#include <RE/Skyrim.h>
#include <REL/Relocation.h>
#include <SKSE/SKSE.h>

#include <fstream>

#ifdef NDEBUG
#	include <spdlog/sinks/basic_file_sink.h>
#else
#	include <spdlog/sinks/msvc_sink.h>
#endif
#pragma warning(pop)

using namespace std::literals;
using namespace std;

namespace logger = SKSE::log;

namespace util
{
	using SKSE::stl::report_and_fail;
}

#define DLLEXPORT __declspec(dllexport)

#define RELOCATION_OFFSET(SE, AE) REL::VariantOffset(SE, AE, 0).offset()


// The Papyrus VM for DispatchStaticCall. The 1.7 beta build (BS_BUILD17, alandtse's CommonLibSSE-NG 22.x) has no
// SkyrimVM::impl member any more; the internal VM singleton is the same object there. SE/AE build unchanged.
#ifdef BS_BUILD17
// alandtse's CommonLibSSE-NG 22.x has no RE::DebugNotification; same game function and IDs as the SE/AE library.
namespace RE
{
	inline void DebugNotification(const char* a_notification, const char* a_soundToPlay = nullptr, bool a_cancelIfAlreadyQueued = true)
	{
		using func_t = void(const char*, const char*, bool);
		static REL::Relocation<func_t> func{ RELOCATION_ID(52050, 52933) };
		func(a_notification, a_soundToPlay, a_cancelIfAlreadyQueued);
	}
}
#endif

namespace BS
{
	// ActorValueOwner vfunc 05 / 06 are named differently in the two libraries (same game functions):
	// SE/AE lib: ModActorValue(av, v) / RestoreActorValue(mod, av, v); 1.7 lib: ModBaseActorValue / ModActorValue(mod, av, v)
	inline void ModAV(RE::ActorValueOwner* a_avo, RE::ActorValue a_av, float a_value)
	{
#ifdef BS_BUILD17
		a_avo->ModBaseActorValue(a_av, a_value);
#else
		a_avo->ModActorValue(a_av, a_value);
#endif
	}
	inline void RestoreAV(RE::ActorValueOwner* a_avo, RE::ACTOR_VALUE_MODIFIER a_mod, RE::ActorValue a_av, float a_value)
	{
#ifdef BS_BUILD17
		a_avo->ModActorValue(a_mod, a_av, a_value);
#else
		a_avo->RestoreActorValue(a_mod, a_av, a_value);
#endif
	}

	// BSAudioManager: BuildSoundDataFromDescriptor in the SE/AE lib is GetSoundHandle in the 1.7 lib (same game function)
	inline bool SoundFromDescriptor(RE::BSAudioManager* a_am, RE::BSSoundHandle& a_handle, RE::BSISoundDescriptor* a_desc)
	{
#ifdef BS_BUILD17
		return a_am->GetSoundHandle(a_handle, a_desc);
#else
		return a_am->BuildSoundDataFromDescriptor(a_handle, a_desc);
#endif
	}

	inline RE::BSScript::IVirtualMachine* PapyrusVM()
	{
#ifdef BS_BUILD17
		return RE::BSScript::Internal::VirtualMachine::GetSingleton();
#else
		auto vm = RE::SkyrimVM::GetSingleton();
		return vm ? vm->impl.get() : nullptr;
#endif
	}
}
