#include "Hooks.h"
#include "MenuDialogs.h"
#include "PresetRuntime.h"
#include "PreviewTextures.h"
#ifdef ORM_SKYRIM_VR
#	include "InputHook.h"
#endif

namespace openrm::hooks
{
	// RaceSexMenu::PostDisplay
	struct PostDisplay
	{
		static void thunk(RE::IMenu* a_menu)
		{
			func(a_menu);

			const auto movie = a_menu->uiMovie.get();
			const auto textures = PreviewTextures::GetSingleton();
			if (!movie || !textures->Initialized()) {
				return;
			}
			textures->ReleaseRetired();
			RE::GFxValue ready;
			if (!movie->GetVariable(&ready, "_root.OpenRaceMenu.ready") || !ready.IsBool() || !ready.GetBool()) {
				return;
			}
			presets::DisplayRuntime(movie);
			dialogs::Publish(movie);
			textures->PaintLookup(movie);
			textures->ThumbnailLookup(movie);
		}
		static inline REL::Relocation<decltype(thunk)> func;
		static constexpr std::size_t                   idx{ 0x6 };

#ifndef ORM_SKYRIM_VR
		static void Install()
		{
			REL::Relocation<std::uintptr_t> table{ RE::VTABLE_RaceSexMenu[0] };
			func = table.write_vfunc(idx, thunk);

			SKSE::log::info("Hooked RaceSexMenu::PostDisplay");
		}
#endif
	};

	MenuWatch* MenuWatch::GetSingleton()
	{
		static auto singleton = new MenuWatch();
		return singleton;
	}

	void MenuWatch::Register()
	{
		const auto ui = RE::UI::GetSingleton();
		const auto sink = GetSingleton();
		if (!ui || sink->registered) {
			return;
		}
		sink->registered = true;
		ui->AddEventSink<RE::MenuOpenCloseEvent>(sink);
	}

	RE::BSEventNotifyControl MenuWatch::ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*)
	{
		if (a_event && !a_event->opening && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
			SKSE::log::debug("RaceSexMenu closed: releasing preset preview work");
			presets::ReleaseScene();
		}
		return RE::BSEventNotifyControl::kContinue;
	}

#ifdef ORM_SKYRIM_VR
	namespace
	{
		static_assert(sizeof(RE::IMenu) == 0x40 && sizeof(RE::RaceSexMenu) == 0x1B8);

		struct MenuSlot
		{
			std::size_t    tableIndex;
			std::uintptr_t tableRVA;
			std::size_t    slot;
			std::uintptr_t targetRVA;

			[[nodiscard]] constexpr std::uintptr_t Offset() const { return tableRVA + slot * sizeof(std::uintptr_t); }

			[[nodiscard]] bool Matches(const REL::Module& a_module) const
			{
				const auto data = a_module.segment(REL::Segment::rdata);
				const auto code = a_module.segment(REL::Segment::textx);
				if (RE::VTABLE_RaceSexMenu[tableIndex].offset() != tableRVA ||
				    data.size() < sizeof(std::uintptr_t) || tableRVA < data.offset() ||
				    Offset() - data.offset() > data.size() - sizeof(std::uintptr_t) ||
				    targetRVA < code.offset() || targetRVA - code.offset() >= code.size()) {
					return false;
				}
				const auto original = a_module.base() + targetRVA;
				return REL::verify_code(a_module.base() + Offset(), &original, sizeof(original));
			}

			[[nodiscard]] bool Replace(std::uintptr_t a_base, std::uintptr_t a_expected, std::uintptr_t a_replacement) const
			{
				const auto address = a_base + Offset();
				return REL::safe_write(address, &a_replacement, sizeof(a_replacement), &a_expected, sizeof(a_expected)) &&
				       REL::verify_code(address, &a_replacement, sizeof(a_replacement));
			}
		};

		// SkyrimVR 1.4.15. IMenu adds its VR methods after RefreshPlatform.
		// MenuEventHandler inserts the wand methods after CanProcess.
		constexpr MenuSlot display{ 0, 0x173F2C8, PostDisplay::idx, 0x52EDE0 };
		constexpr MenuSlot inputSlot{ 1, 0x173F328, 1, 0x8E0AC0 };
	}

	bool Compatible()
	{
		const auto& module = REL::Module::get();
		if (!REL::Module::IsVR() || module.version() != SKSE::RUNTIME_VR_1_4_15 ||
		    !display.Matches(module) || !inputSlot.Matches(module)) {
			SKSE::log::error("Incompatible Skyrim VR RaceSexMenu layout or an existing hook. Skipping both menu hooks.");
			return false;
		}
		return true;
	}

	bool Install()
	{
		if (!Compatible()) {
			return false;
		}
		const auto base = REL::Module::get().base();
		const auto originalDisplay = base + display.targetRVA;
		const auto originalInput = base + inputSlot.targetRVA;
		const auto displayHook = reinterpret_cast<std::uintptr_t>(&PostDisplay::thunk);
		const auto inputHook = input::Prepare(originalInput);
		PostDisplay::func = originalDisplay;
		if (!display.Replace(base, originalDisplay, displayHook)) {
			SKSE::log::error("Could not install the VR RaceSexMenu display hook");
			return false;
		}
		if (!inputSlot.Replace(base, originalInput, inputHook)) {
			// Only restore a slot that still belongs to this plugin.
			const bool restored = display.Replace(base, displayHook, originalDisplay);
			SKSE::log::error("Could not install the VR RaceSexMenu input hook. Restored display hook: {}", restored);
			return false;
		}
		SKSE::log::info("Verified and installed VR RaceSexMenu PostDisplay and CanProcess hooks");
		return true;
	}
#else
	void Install()
	{
		PostDisplay::Install();
	}
#endif
}
