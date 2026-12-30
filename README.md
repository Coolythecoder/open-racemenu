# OpenRaceMenu frontend for OpenRaceMenuBackend

This fork of [Wuerfelhusten's OpenRaceMenu 1.0.1](https://github.com/Wuerfelhusten/open-racemenu/tree/04649d66252c3ba0668a1fd8fb9c232b0f6a1247)
provides the interface and native companion sources for [OpenRaceMenuBackend](https://github.com/Coolythecoder/OpenRaceMenuBackend).
The UI-only package includes the menu movies, translations and default settings.
The backend builds the three matching DLLs for your runtime.

## Requirements

- Desktop profiles use the matching backend, SKSE and Address Library for Skyrim SE 1.5.97 or 1.6.640 through 1.7.x.
- Skyrim VR 1.4.15 has a separate **experimental** build. Read the [VR test instructions](https://github.com/Coolythecoder/OpenRaceMenuBackend/blob/main/VR.md) before installing.

## Installation

Install the combined Open Source RaceMenu installer for your game. Disable
standalone UI packages and original RaceMenu. The UI-only build is an input
to that installer. Keep one interface provider and one set of DLLs.

## Preset tools and history in 1.4

With the matching backend, highlight a preset and choose **Tools** or press
**I**. On a controller, open **List options** and select **Tools and details**.
If a 3D preview fails, the highlighted file can still be inspected.

- **Check dependencies** lists issues with the selected file.
- **Choose parts to load** starts with all groups set to **Keep**. Toggle
  the groups to import. **Repair missing cosmetics** requests safe fallbacks.
  Review the selection and confirm before applying. Your current race and
  sex stay in place. The ordinary **Apply preset** command still loads a full
  preset, including its chosen race and sex.
- **Undo appearance edit**, **Redo appearance edit** and **Save checkpoint**
  are available without a selected file. In Sliders, choose **History** or
  press **I** to reach them directly. Sculpt retains its own stroke history.
- After a slider, paint or Sculpt edit, the menu requests a checkpoint after
  900 ms of inactivity. It waits for open pickers, drags and gestures to
  finish. Changes made just before a crash may be missing. If a compatible
  recovery exists, choose **Recover unfinished edits** or **Discard recovery**
  and confirm. Confirm the character before recovering edits.

## Paints and skin textures

Open a tint or overlay slot and choose **Texture**. The picker keeps the registered
entries and supplements them from the backend's `ORM_PaintCatalog` v1 service.
It reads a fresh snapshot on each opening. Makeup follows the current player race and sex.
The native mask sliders keep their original order. Tattoos use their diffuse image for
previews and send the additional material paths when applied. Cancel restores the original choice.

**View base skin texture** shows the current third-person diffuse path when the backend
can identify an attached skin surface. The path is read-only. If the catalog is unavailable,
the picker falls back to the menu's ordinary registrations.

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

The archive is `build/release/OpenRaceMenu-UI-1.0.1-backend.zip`. The original upstream
`package_mod` target builds a separate desktop companion for the original RaceMenu.
Use `package_ui` with OpenRaceMenuBackend.

Run `node tests/editor-tools.js` with Node.js 18 or newer to exercise the
menu actions and timer ordering against a simulated native bridge. This
check does not render the Flash movies or start Skyrim.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). Third-party work: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
