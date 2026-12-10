# Scroll Zoom ReFined

A Fallout 4 F4SE plugin using Dear Modding's CommonLibF4 fork. While aiming through iron
sights, the mouse wheel adjusts the equipped weapon's zoom multiplier. The
plugin logs a bounded snapshot when aiming begins and restores the original
multiplier when aiming ends.

Press F6 (rebindable in F4SE Menu Framework) to open the input-blocking settings
window. It can also be opened from the Scroll Zoom ReFined section of the
framework's menu. Use its Close button to return to the game.

The window provides the multiplier step (default 0.5), minimum and maximum
zoom limits (defaults 1 and 4), and X/Y/Z camera offsets added to that weapon's
original offsets while aiming. By default, limits are ratios relative to each
weapon's original multiplier. Enable **Absolute zoom limits** to use them as
direct zoom multipliers instead. Switching modes retains the entered numbers
and may immediately clamp the current zoom. The mode is saved per profile;
existing profiles default to relative limits. For compatibility, the JSON
fields remain named `minZoomRatio` and `maxZoomRatio` in both modes.
Offsets default to zero and are restored on aim end when still owned by the
plugin. Zoom is available for weapons with valid positive multipliers, including
those below 3. The game's own camera behavior may limit some zoom levels.

Yaw, pitch and roll default to zero and are specified in degrees (-180 to 180).
For nonzero rotation, the plugin inserts or reuses a helper above `Chest`,
updates its rotation while aiming with the settings window open, and applies
it once on closing the window and on subsequent aim entries. Rotation is
restored when aiming ends, if the transform has not been changed by another
system. The helper remains in the scene as an identity pass-through after
restoration. Preview and node insertion require in-game validation.

Valid changes apply immediately, globally rather than per weapon, but are not
saved automatically. Use **Save** before switching profiles or exiting.
Invalid values are not applied. Save failures are shown in the UI and logged.
The old Documents text file is no longer read.

The settings window manages profiles containing all settings. The undeletable
**Default** profile uses `scroll_zoom_refined\master_settings.json`
next to the plugin DLL (`Data\F4SE\Plugins\`). Other profiles use individual
JSON files in `scroll_zoom_refined\profiles`. Choose a profile in the dropdown
to load it. **Create new profile** creates and activates a profile with default
values. **Duplicate current profile** creates and activates a profile containing
the current values, including unsaved edits. Neither overwrites existing profiles.
The active profile is remembered in `scroll_zoom_refined\active_profile.txt`.
F7 cycles through Default and then profiles in alphabetical order;
configure the key in the framework's Settings section.
Mouse 4 and Mouse 5 are also available when supported by the installed F4SE
Menu Framework version. Mouse bindings may also activate the game's controls.
An older custom profile named `Default` appears as `Default (profile)` to
distinguish it from the built-in profile.

The **Open Node Debugger** button opens the debugger, which scans the
first-person scene tree returned by `player->Get3D(true)`, logs whether it
matches `firstPerson3D`, and allows selecting nodes. **Apply To Selected**
and **Insert Chest Helper + Apply** use the angles from the settings window
for one-shot tests. The debug test remains active when the debugger closes and
can be restored after reopening it. UI actions run on the game thread.
[F4SE Menu Framework](https://github.com/DCCStudios/F4SEMenuFramework) must be
installed separately; without it the debugger is disabled and zoom still works.
Its header is vendored under `src\third_party`.
Inserted nodes are intentionally retained for process lifetime to avoid
cross-heap destruction during scene-tree teardown.

The per-profile **Static optics** setting enables FineZoom2-style model FOV
compensation while scoped. It defaults to enabled, including for existing
profiles without the setting. Disable it to stop compensation and restore the
previous model FOV where still owned by this plugin. The current zoom level is
temporary and resets when aiming ends; use **Save** to persist profile changes.

The per-profile **See Through Scopes** setting defaults to on, including for
existing profiles. When off, the plugin experimentally requests the same player
subgraph reset used by STS-compatible side-aim scripts to prevent the scope
model switch. Changes while aiming also request an immediate reset or, when
enabling, experimentally send `sightedStateEnter` to the subgraph. If live
switching does not work, release aim and aim again. This does not explicitly
enable the vanilla scope overlay; live switching requires in-game testing.

The current build declares support for Fallout 4 1.10.163 and 1.11.240; both
require in-game validation after the CommonLib migration. Runtime-specific
Address Library IDs are used for each version, and game-data
initialization is queued onto F4SE's game task interface. Use F4SE 0.6.23 or
newer for runtime 1.10.163, and F4SE 0.7.9 or newer for runtime 1.11.240.
Chest helper insertion is enabled on both runtimes, but is unverified on 1.11.240.

## Build

Requirements: Visual Studio 2022 C++ tools, Git, and XMake 3.0.0 or newer.
F4SE Menu Framework and the appropriate Address Library and F4SE versions must be
installed in Fallout 4. Run these commands from the `fine_zoom_3` directory:

```powershell
git clone --no-checkout https://github.com/Dear-Modding-FO4/commonlibf4.git .deps\commonlibf4
git -C .deps\commonlibf4 checkout --detach 0cf3f59b773dc13662f5e823ff57521ed738867d
git -C .deps\commonlibf4 submodule update --init --recursive
xmake f -m releasedbg -a x64
xmake build
xmake build settings_tests
xmake run settings_tests
```

CommonLibF4 is statically linked and is licensed GPL-3.0-or-later with
exceptions. Consult its license and exceptions before distributing binaries;
source-distribution obligations apply.
