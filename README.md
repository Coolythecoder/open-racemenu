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

## Preview memory in 1.5

The preset browser waits for a preview request. Browsing filenames no longer
prepares neighboring actors or their temporary tint files. The first preview
of a new choice may take longer. Closing the browser releases its scene,
material and tint caches when pending work finishes.

Head-part thumbnails are checked as you browse. The first visit to a page
may show placeholders while images load. Keep your existing thumbnail cache.
Large DDS files without a suitable mip level are processed in strips to
reduce peak memory during preview generation. The game still uses your
original meshes and textures.

## Preset tools and history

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

### Saved looks and Sculpt projects in 1.5

With the 1.5 backend, you can keep looks and editable Sculpt projects on
disk between sessions. Both lists show files for your current race and sex.
These files have their own formats, separate from presets and game saves.

- **History → Compare A / B** lets you save either filled slot with
  **Save A as...** or **Save B as...**. To bring a look back, choose
  **Saved looks**, pick its name and choose A or B. Confirm before replacing
  a filled slot. Loading into a slot leaves your character unchanged.
  Select the highlighted **Show A** or **Show B** to apply it with Undo.
- **Sculpt → History and layers → Sculpt layers → Save project as...**
  saves the editable stack, masks, part visibility and locks. **Open project**
  requires a matching head. Confirming replaces the current Sculpt edits,
  masks and layers and clears stroke undo. Save work you want to keep first.

Type a filename of 1–48 characters without an extension, or accept the
suggested name with **Enter** or the controller's **A** button. **Escape**
or **B** cancels. Overwriting an existing file requires confirmation.
If another race or sex already uses the suggested name, start the save
again for a new suggestion. The backend stores files under
`Data/SKSE/Plugins/CharGen/OpenRaceMenu/` in `Looks` (`.ormlook`) and
`Projects` (`.ormsculpt`).

### Editing controls in 1.5 and later

The matching 1.5 backend enables these controls. A 1.4 backend retains
its original selection and history commands.

- **Choose parts to load → Preset strength** starts at 100%. Use left or
  right to adjust, then **Use this amount**, or choose a fixed percentage.
  Back cancels a pending adjustment. At 1–99%, select native face, eye,
  nose or lip sliders, compatible Sculpt offsets, or body weight and owned
  morphs. The remaining groups and cosmetic repair are hidden. Return to
  100% to restore those choices. Review the groups and percentage before
  applying. Full **Apply preset** ignores this control.
- **History → Compare A / B** stores two looks for the current editor
  session. Store A, make edits, then store B. **Show A** or **Show B**
  applies that appearance and returns to Sliders. Undo restores the previous
  appearance. Replacing a slot asks for confirmation. Closing the editor or
  changing race or sex clears both slots. Controller users can also open
  **Compare A / B** through the preset list options.
- **Sculpt → History and layers → Sculpt layers** manages up to eight
  layers above the starting shape. Add a layer or choose an existing one.
  Select a visible layer at 100% opacity to sculpt, clear or import. Adjust
  opacity from 0–100% to blend the result, or hide a layer to compare.
  Changing layers resets the stroke history. The layer stack lasts for the
  current Sculpt session. Returning to Sliders keeps the combined shape.
  Game saves and presets contain that shape without the editable layers.
  In 1.5, save a project before leaving Sculpt to keep the layers.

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

Run `node tests/editor-tools.js` and `node tests/preset-browsing.js` with
Node.js 18 or newer. The tests simulate the native bridge and check editor
actions, timer ordering and preview requests without starting Skyrim.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). Third-party work: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
