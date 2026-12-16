# ReFined Zoom

A Fallout 4 F4SE plugin using Dear Modding's CommonLibF4 fork. While aiming through iron
sights, the mouse wheel adjusts the equipped weapon's zoom multiplier. The
plugin logs a bounded snapshot when aiming begins and restores the original
multiplier when aiming ends.

Press F6 (rebindable in F4SE Menu Framework) to open the input-blocking settings
window. It can also be opened from the ReFined Zoom section of the
framework's menu. Use its Close button to return to the game.

The window provides the multiplier step (default 0.5), minimum and maximum
zoom limits (both default to 1), and X/Y/Z camera offsets added to that weapon's
original offsets while aiming. By default, limits are ratios relative to each
weapon's original multiplier. Enable **Absolute zoom limits** to use them as
direct zoom multipliers instead. Switching modes retains the entered numbers
and may immediately clamp the current zoom. Equal minimum and maximum values
lock the zoom at that value. The mode is saved per profile. The JSON
fields remain named `minZoomRatio` and `maxZoomRatio` in both modes.
Offsets default to zero and are restored on aim end when still owned by the
plugin. Enable **Absolute offset** to use the offsets as absolute positions in
the weapon's sighted camera space instead of adding them to the weapon's own
camera offset; **Use weapon's camera offset** fills the offset fields with the
equipped weapon's camera offset from its zoom data, which is a useful starting
point for absolute mode. While absolute offset is enabled, all offsets are
zero, and the equipped weapon has zoom data, the settings show a hint pointing
at that button. The `absoluteOffset` JSON field is required. On
aim-in and aim-out, offsets and model rotation transition between
zero and their configured values over the weapon's sighted transition time.
While aiming, switching profiles transitions from the current values to the new
profile's values over the same time. If that time is unavailable, invalid or
zero, the values apply immediately. Zoom is available for weapons with valid
positive multipliers, including those below 3. The game's own camera behavior
may limit some zoom levels.

Yaw, pitch and roll default to zero and are specified in degrees (-180 to 180).
For nonzero rotation, the plugin inserts or reuses a helper above `Chest`,
updates its rotation during transitions and when settings change, and restores
it after aim-out if the transform has not been changed by another system. The
helper remains in the scene as an identity pass-through after restoration.
Preview and node insertion require in-game validation.

Valid changes apply immediately for the active profile, but are not
saved automatically. Use **Save** before switching profiles or exiting.
Invalid values are not applied. Save failures are shown in the UI and logged.
The old Documents text file is no longer read.

The settings window's left panel manages profiles containing all settings.
Profiles use individual JSON files in `refined_zoom` next to
the plugin DLL (`Data\F4SE\Plugins\`). There is no special default profile;
when no profiles exist, unsaved built-in defaults are used.
Profiles have signed integer
**Layer** and **Priority** values. Existing profiles default to 0 for both.
Profiles without weapon rules match any weapon. Each rule appears in the
profile panel as a collapsible card summarizing its weapon, required
attachments, and required keywords; expanding it lists every attachment and
keyword with an inline remove button. **Add empty rule** creates a rule with no
weapon set, which matches any weapon. Right-click a rule card header to open
its menu: **Add weapon/attachment/keyword...** opens a picker window where you
search loaded forms by name, editor ID, plugin, or hexadecimal local form ID
(type selector: Weapons / Attachments / Keywords) and add each result to that
rule; adding a weapon replaces the rule's weapon. The same menu offers
**Remove weapon** and **Remove rule**. Nothing is added implicitly. A rule requires all listed attachments and all listed keywords
(keyword editor IDs; keywords from the weapon record and keywords applied by
installed OMODs count together; an empty list places no keyword constraint).
A rule with no weapon set matches any weapon; right-click a card header and
choose **Remove weapon** to clear its weapon. Multiple weapon rules are
alternatives. Save the profile to apply the changes. Profile JSON requires
local IDs as hexadecimal strings, for example `"0x001234"`; decimal IDs are not
accepted. Records can be refreshed after loading a game.

Enable **Power armor only** to consider a profile only while wearing power
armor. It defaults to off, so existing profiles match both in and out of power
armor. Save the profile to apply changes to this rule.

Profiles are cached in memory and refreshed when a save is loaded or a new
game starts. External edits are picked up then; unsaved UI edits are discarded.
Create, save, and delete update the cache after the file operation succeeds. If
any profile cannot be read, the previous settings remain active and matching is
paused until the files are fixed and a save is loaded again.

On weapon or attachment changes, weapon and attachment rules are checked first.
The highest-priority matching profile in each layer wins; profiles may share a
layer and priority, with alphabetical order breaking ties. The current layer
is retained if it has a winner; otherwise the lowest matching layer is chosen.
If nothing matches, the active profile is cleared and unsaved built-in defaults
are restored; saved profiles are not changed. The profile list can
be filtered to active or inactive profiles; choosing an active profile activates it, while
choosing another opens it for editing without activating it. **Create new profile** and **Save as**
create a profile without overwriting existing profiles and
open it for editing. **Save as** copies the current profile's settings into the
new profile; with no profile selected it falls back to a plain create. The
suggested name is derived from the selected profile's name with the first free
trailing number ("Profile 3" becomes "Profile 4", "Sniper" becomes "Sniper 2").
If no profile is active, the new profile is activated.
With **For current weapon** checked (enabled only while a weapon with zoom data
is equipped), creating instead seeds a weapon-specific profile: a rule for the
equipped weapon, absolute offsets filled from the weapon's camera offset, and a
one-time forced activation that ignores layer and priority. With the option
unavailable or unchecked, creation makes a plain empty profile.
Matching is triggered by equipment, inventory and player furniture events and
when the weapon workbench closes, rather than by a periodic weapon check.
The active profile is not saved; it is chosen by matching on load. The global debug
logging flag is stored in `Data\F4SE\Plugins\refined_zoom.json` and toggled
by **Debug logging** in the framework's Settings section (default: `false`);
it applies immediately. When enabled, the log includes animation graph events
received by the player and sighted-state transitions. Not every animation
graph input is necessarily reported as a player event.
Mouse 4 cycles through the winning profiles in ascending layer order. If no profile
matches, cycling uses the built-in defaults. Configure the key in
the framework's Settings section. Each action has a keyboard/mouse binding and
a controller binding. The controller's B button also cycles profiles by
default; D-pad up and down zoom in and out while aiming. The alternative
keyboard/mouse zoom bindings and controller settings binding start unbound.
The mouse wheel continues to adjust zoom. Keyboard, mouse-button and controller
zoom hotkeys repeat every 100 ms while held, after the initial step.
Existing saved keyboard bindings are preserved. Bindings with nonzero defaults
cannot be unbound in the UI due to a framework persistence limitation.
The framework warns about detected binding conflicts; game controls may still
activate when a binding is used. Changing these bindings requires a framework
build with the modifier-binding API; controller modifiers are keyboard keys.

The **Node Debugger** section of the framework menu scans the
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
previous model FOV where still owned by this plugin. Enable **Remember zoom
level** to remember a profile's last adjusted zoom across aiming and profile
switches, including weapon changes. It defaults to off, including for existing
profiles. The remembered multiplier is clamped to the current weapon's bounds.
Zoom memory is not saved and is cleared when disabled, loading a save, or
starting a new game; use **Save** to persist the setting.
When zoom is not remembered, it resets to the weapon's original multiplier if
that is within the profile's limits; otherwise it resets to the profile minimum.

The per-profile **See Through Scopes** setting defaults to on, including for
existing profiles. When off, the plugin requests the same player
subgraph reset used by STS-compatible side-aim scripts to prevent the scope
model switch. Changes while aiming also request an immediate reset or, when
enabling, send `sightedStateEnter` to the subgraph. This does not explicitly
enable the vanilla scope overlay. While still aiming with the setting off,
the plugin also requests a reset when the player animation graph re-enters the
sighted state, such as during some crouch and jump transitions.

The current build declares support for Fallout 4 1.10.163 and 1.11.240. Runtime-specific
Address Library IDs are used for each version, and game-data
initialization is queued onto F4SE's game task interface. Use F4SE 0.6.23 or
newer for runtime 1.10.163, and F4SE 0.7.9 or newer for runtime 1.11.240.

## Build

Requirements: Visual Studio 2022 C++ tools, Git, and XMake 3.0.0 or newer.
F4SE Menu Framework and the appropriate Address Library and F4SE versions must be
installed in Fallout 4. Run these commands from the root directory:

```powershell
git clone --no-checkout https://github.com/Dear-Modding-FO4/commonlibf4.git .deps\commonlibf4
git -C .deps\commonlibf4 checkout --detach 0cf3f59b773dc13662f5e823ff57521ed738867d
git -C .deps\commonlibf4 submodule update --init --recursive
xmake f -m releasedbg -a x64
xmake build
xmake build settings_tests
xmake run settings_tests
```

Dear Modding's fork of CommonLibF4 is statically linked and is licensed GPL-3.0-or-later with
exceptions. Consult its license and exceptions before distributing binaries;
source-distribution obligations apply.
F4SE Menu Framework headers by DCCStudios
F4SE by F4SE project