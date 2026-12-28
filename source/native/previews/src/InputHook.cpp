#include "InputHook.h"
#ifdef ORM_SKYRIM_VR
#	include <cmath>
#else
#	include "InputCapture.h"
#endif

namespace openrm::input
{
	namespace
	{
#ifdef ORM_SKYRIM_VR
		// Keep touchpad position/swipe, virtual keyboard and mouse-look events
		// native. Those events do not have the gamepad thumbstick layout.
		bool controller(RE::INPUT_DEVICE a_device)
		{
			switch (a_device) {
			case RE::INPUT_DEVICE::kGamepad:
			case RE::INPUT_DEVICE::kVivePrimary:
			case RE::INPUT_DEVICE::kViveSecondary:
			case RE::INPUT_DEVICE::kOculusPrimary:
			case RE::INPUT_DEVICE::kOculusSecondary:
			case RE::INPUT_DEVICE::kWMRPrimary:
			case RE::INPUT_DEVICE::kWMRSecondary:
				return true;
			default:
				return false;
			}
		}
#else
		RE::MenuEventHandler* currentHandler = nullptr;
		InputCapture          capture;
#endif

		// RaceSexMenu::CanProcess
		struct CanProcess
		{
			static bool thunk(RE::MenuEventHandler* a_handler, RE::InputEvent* a_event)
			{
				const bool accepted = func(a_handler, a_event);
				if (!a_event) {
					return accepted;
				}
#ifdef ORM_SKYRIM_VR
				if (!accepted || a_event->GetEventType() != RE::INPUT_EVENT_TYPE::kThumbstick ||
				    !controller(a_event->GetDevice())) {
					return accepted;
				}
#endif
				const auto movie = static_cast<RE::RaceSexMenu*>(a_handler)->uiMovie.get();
				if (a_event->GetEventType() == RE::INPUT_EVENT_TYPE::kThumbstick) {
					const auto stick = a_event->AsThumbstickEvent();
					if (!stick || (!stick->IsRight() && !stick->IsLeft()) || !movie) {
						return accepted;
					}
#ifdef ORM_SKYRIM_VR
					// Menu.as accepts the left stick only for an active color
					// field. The right stick controls the desktop preset preview.
					const auto valid = [](float v) { return std::isfinite(v) && v >= -1.0f && v <= 1.0f; };
					if (!stick->IsLeft() || !valid(stick->xValue) || !valid(stick->yValue)) {
						return accepted;
					}
#endif
					RE::GFxValue args[3];
					args[0].SetNumber(stick->xValue);
					args[1].SetNumber(stick->yValue);
					args[2].SetBoolean(stick->IsLeft());
					RE::GFxValue used;
					if (movie->Invoke("_root.OpenRaceMenu.thumbstick", &used, args, 3) && used.IsBool() && used.GetBool()) {
						return false;
					}
					return accepted;
				}
#ifndef ORM_SKYRIM_VR
				if (a_event->GetDevice() != RE::INPUT_DEVICE::kMouse) {
					return accepted;
				}
				if (currentHandler != a_handler) {
					currentHandler = a_handler;
					capture = {};
				}

				const auto cursor = RE::MenuCursor::GetSingleton();
				if (!movie || !cursor) {
					capture = {};
					return accepted;
				}
				const auto&   point = cursor->GetRuntimeData();
				RE::GViewport viewport;
				movie->GetViewport(&viewport);
				const auto frame = movie->GetVisibleFrameRect();
				if (viewport.width <= 0 || viewport.height <= 0) {
					capture = {};
					return accepted;
				}
				RE::GFxValue args[2];
				args[0].SetNumber(frame.left + (point.cursorPosX - viewport.left) * (frame.right - frame.left) / viewport.width);
				args[1].SetNumber(frame.top + (point.cursorPosY - viewport.top) * (frame.bottom - frame.top) / viewport.height);
				RE::GFxValue policy;
				if (!movie->Invoke("_root.OpenRaceMenu.blocksCharacterLook", &policy, args, 2) || !policy.IsBool()) {
					capture = {};
					return accepted;
				}
				const bool overUI = policy.GetBool();
				if (a_event->GetEventType() == RE::INPUT_EVENT_TYPE::kButton) {
					const auto button = a_event->AsButtonEvent();
					if (button->GetIDCode() == RE::BSWin32MouseDevice::Key::kLeftButton && capture.Button(button->IsPressed(), button->IsDown(), overUI)) {
						return false;
					}
					// clears the game's drag flag
				} else if (a_event->GetEventType() == RE::INPUT_EVENT_TYPE::kMouseMove) {
					// the game drops mouse moves while a gamepad is enabled, which stops turning the character
					return !capture.Move(overUI);
				}
#endif
				return accepted;
			}
			static inline REL::Relocation<decltype(thunk)> func;
#ifndef ORM_SKYRIM_VR
			static constexpr std::size_t                   idx{ 0x1 };

			static void Install()
			{
				REL::Relocation<std::uintptr_t> table{ RE::VTABLE_RaceSexMenu[1] };
				func = table.write_vfunc(idx, thunk);

				SKSE::log::info("Hooked RaceSexMenu::CanProcess");
			}
#endif
		};
	}

#ifdef ORM_SKYRIM_VR
	std::uintptr_t Prepare(std::uintptr_t a_original)
	{
		CanProcess::func = a_original;
		return reinterpret_cast<std::uintptr_t>(&CanProcess::thunk);
	}
#else
	void Install()
	{
		CanProcess::Install();
	}
#endif
}
