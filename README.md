# OpenRaceMenu frontend for OpenRaceMenuBackend

This fork of [Wuerfelhusten's OpenRaceMenu 1.0.1](https://github.com/Wuerfelhusten/open-racemenu/tree/04649d66252c3ba0668a1fd8fb9c232b0f6a1247)
provides the interface and native companion sources for [OpenRaceMenuBackend](https://github.com/Coolythecoder/OpenRaceMenuBackend).
The UI-only package includes the menu movies, translations and default settings.
The backend builds the three matching DLLs for your runtime.

## Requirements

- Desktop profiles use the matching backend, SKSE and Address Library for Skyrim SE 1.5.97 or 1.6.640 through 1.7.x.
- Skyrim VR 1.4.15 has a separate **experimental** build. Read the [VR test instructions](https://github.com/Coolythecoder/OpenRaceMenuBackend/blob/main/VR.md) before installing.

## Installation

Install the UI-only ZIP and the backend package for your game. Disable original RaceMenu.
If you already use the original OpenRaceMenu 1.0.1 interface, the same menu files work with the matching backend DLLs.
Keep one interface provider and one set of DLLs.

## VR development

The backend's `plugin-vr` preset selects the VR-only CommonLib layout and compiles this companion
with `ORM_SKYRIM_VR`. It checks the original RaceSexMenu display and input slots against
[outtamercy's capture](https://github.com/outtamercy/SSE-and-VR-exe-dump/tree/81c501ea383d477b54057809a12c7c5a4db1df36)
before installing either hook. A conflicting hook disables the preview integration.
The left stick can control an active color field. Wand swipes, right stick, mouse and keyboard events
remain with the game. The separate preset browser actor is disabled. Headset testing is pending.

## Building

Build the interface on Windows with Visual Studio 2026, CMake 4.2 and Java.

```
cmake --preset release
cmake --build --preset release --target package_ui
```

The archive is `build/release/OpenRaceMenu-UI-1.0.1.zip`. The original upstream
`package_mod` target builds a separate desktop companion for the original RaceMenu.
Use `package_ui` with OpenRaceMenuBackend.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). Third-party work: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
