# ReFined Zoom — User Guide

## Opening the settings window

Press F6 (rebindable in F4SE Menu Framework) to open the input-blocking
settings window. It can also be opened from the ReFined Zoom section of the
framework's menu. Use its Close button to return to the game.

[F4SE Menu Framework](https://github.com/DCCStudios/F4SEMenuFramework) must be
installed separately.

## Zoom

While aiming through iron sights, the mouse wheel adjusts the equipped
weapon's zoom multiplier. The plugin logs a bounded snapshot when aiming
begins and restores the original multiplier when aiming ends. Zoom is
available for weapons with valid positive multipliers, including those below
3. The game's own camera behavior may limit some zoom levels.

- **Multiplier step** (default 0.5) — how much one wheel notch changes the
  multiplier.
- **Minimum/maximum zoom limits** (both default to 1) — by default these are
  ratios relative to each weapon's original multiplier. Enable **Absolute zoom
  limits** to use them as direct zoom multipliers instead. Switching modes
  retains the entered numbers and may immediately clamp the current zoom.
  Equal minimum and maximum values lock the zoom at that value. The mode is
  saved per profile. The JSON fields remain named `minZoomRatio` and
  `maxZoomRatio` in both modes.
- **Remember zoom level** — remembers a profile's last adjusted zoom across
  aiming and profile switches, including weapon changes. Defaults to off. The
  remembered multiplier is clamped to the current weapon's bounds. Zoom memory
  is not saved and is cleared when disabled, loading a save, or starting a new
  game; use **Save** to persist the setting. When zoom is not remembered, it
  resets to the weapon's original multiplier if that is within the profile's
  limits; otherwise it resets to the profile minimum.

## Camera offsets and rotation

X/Y/Z camera offsets are added to the weapon's original offsets while aiming.
Offsets default to zero and are restored on aim end when still owned by the
plugin.

- **Absolute offset** — uses the offsets as absolute positions in the weapon's
  sighted camera space instead of adding them to the weapon's own camera
  offset. **Use weapon's camera offset** fills the offset fields with the
  equipped weapon's camera offset from its zoom data, which is a useful
  starting point for absolute mode. While absolute offset is enabled, all
  offsets are zero, and the equipped weapon has zoom data, the settings show a
  hint pointing at that button. The `absoluteOffset` JSON field is required.
- **Yaw, pitch and roll** — default to zero and are specified in degrees
  (-180 to 180). Each drives one axis of the player root frame: pitch the
  X axis, yaw the Z axis, roll the Y axis. The three are applied in the order
  roll, yaw, pitch: roll cants the weapon without moving the aim direction,
  then yaw and pitch aim from that orientation. The angles are expressed in
  the player root frame, which is camera-aligned while aiming, so the same
  values produce the same screen-space tilt on any rotation bone. For nonzero rotation, the plugin
  inserts or reuses a helper above the configured rotation bone (default
  `Chest`, set by the **Rotation bone** input in the framework's Settings
  section), updates its rotation each frame by converting the root-frame
  angles into the bone's local frame, and restores it after aim-out if the
  transform has not been changed by another system. The helper remains in
  the scene as an identity pass-through after restoration. Preview and node
  insertion require in-game validation.

On aim-in and aim-out, offsets and model rotation transition between zero and
their configured values over the weapon's sighted transition time. While
aiming, switching profiles transitions from the current values to the new
profile's values over the same time. If that time is unavailable, invalid or
zero, the values apply immediately.

## Static optics

The per-profile **Static optics** setting enables Fine Zoom-style model FOV
compensation while scoped. It defaults to enabled, including for existing
profiles without the setting. Disable it to stop compensation and restore the
previous model FOV where still owned by this plugin.

## See Through Scopes

The per-profile **See Through Scopes** setting defaults to on, including for
existing profiles. When on, the plugin does not interfere with See Through
Scopes. When off, the plugin requests the same player subgraph reset used by
STS-compatible side-aim scripts to prevent the scope model switch. Changes
while aiming also request an immediate reset or, when enabling, send
`sightedStateEnter` to the subgraph. This does not explicitly enable the
vanilla scope overlay. While still aiming with the setting off, the plugin
also requests a reset when the player animation graph re-enters the sighted
state, such as during some crouch and jump transitions.

## Profiles

The settings window's left panel manages profiles containing all settings.
Profiles use individual JSON files in `refined_zoom` next to the plugin DLL
(`Data\F4SE\Plugins\`). There is no special default profile; when no profiles
exist, the mod is inactive (see [Matching](#matching)).

- **Save** — valid changes apply immediately for the active profile but are
  not saved automatically. Use **Save** before switching profiles or exiting.
  Invalid values are not applied. Save failures are shown in the UI and logged.
- **Save as** — copies the current profile's settings into a new profile named
  by the name field; with no profile selected it falls back to a plain create.
- **Create new profile** — creates an empty profile. With **For current
  weapon** checked (enabled only while a weapon with zoom data is equipped),
  creation instead seeds a weapon-specific profile: a rule for the equipped
  weapon, absolute offsets filled from the weapon's camera offset, and a
  one-time forced activation that ignores layer and priority. With the option
  unavailable or unchecked, creation makes a plain empty profile.
- **Delete** — removes the selected profile.

The suggested name for new profiles is derived from the selected profile's
name with the first free bracketed number ("Default" becomes "Default (2)",
"Default (2)" becomes "Default (3)"). If no profile is active, the new profile
is activated.

Profiles are cached in memory and refreshed when a save is loaded or a new
game starts. External edits are picked up then; unsaved UI edits are
discarded. Create, save, and delete update the cache after the file operation
succeeds. Invalid or unreadable profile files are skipped with a log message;
the remaining profiles continue to work.

## Weapon rules

Profiles without weapon rules match any weapon. Each rule appears in the
profile panel as a collapsible card summarizing its weapon, required
attachments, and required keywords; expanding it lists every attachment and
keyword with an inline remove button.

- **Add empty rule** creates a rule with no weapon set, which matches any
  weapon.
- Right-click a rule card header to open its menu: **Add weapon/attachment/
  keyword...** opens a picker window where you search loaded forms by name,
  editor ID, plugin, or hexadecimal local form ID (type selector: Weapons /
  Attachments / Keywords) and add each result to that rule; adding a weapon
  replaces the rule's weapon. The same menu offers **Remove weapon** and
  **Remove rule**. Nothing is added implicitly.
- A rule requires all listed attachments and all listed keywords (keyword
  editor IDs; keywords from the weapon record and keywords applied by
  installed OMODs count together; an empty list places no keyword constraint).
- Multiple weapon rules are alternatives. Save the profile to apply changes.

Enable **Power armor only** to consider a profile only while wearing power
armor. It defaults to off, so existing profiles match both in and out of power
armor. Save the profile to apply changes to this rule.

## Matching

Profiles have signed integer **Layer** and **Priority** values. Existing
profiles default to 0 for both. On weapon or attachment changes, weapon and
attachment rules are checked first. The highest-priority matching profile in
each layer wins; profiles may share a layer and priority, with alphabetical
order breaking ties. The current layer is retained if it has a winner;
otherwise the lowest matching layer is chosen.

If nothing matches, the active profile is cleared and the mod becomes
inactive: it applies no zoom, camera, or See Through Scopes changes until a
profile matches again. Saved profiles are not changed.

Matching is triggered by equipment, inventory and player furniture events and
when the weapon workbench closes, rather than by a periodic weapon check. The
active profile is not saved; it is chosen by matching on load.

The profile list can be filtered to active or inactive profiles; choosing an
active profile activates it, while choosing another opens it for editing
without activating it.

## Hotkeys and controller bindings

| Action | Default binding | Notes |
|---|---|---|
| Cycle profiles | Mouse 4 | Cycles winning profiles in ascending layer order; no effect if no profile matches |
| Zoom in / out | Mouse wheel | Active while aiming with a supported profile |
| Zoom in / out (alt) | Unbound | Keyboard/mouse-button and controller D-pad up/down bindings start unbound |
| Cycle profiles (controller) | B button | Also cycles profiles |
| Open settings | F6 | Rebindable in the framework's Settings section |

Each action has a keyboard/mouse binding and a controller binding; configure
them in the framework's Settings section. Keyboard, mouse-button and
controller zoom hotkeys repeat every 100 ms while held, after the initial
step. Existing saved keyboard bindings are preserved. Bindings with nonzero
defaults cannot be unbound in the UI due to a framework persistence
limitation. The framework warns about detected binding conflicts; game
controls may still activate when a binding is used. Changing these bindings
requires a framework build with the modifier-binding API; controller
modifiers are keyboard keys.

## Node Debugger

The **Node Debugger** section of the framework menu scans the first-person
scene tree returned by `player->Get3D(true)`, logs whether it matches
`firstPerson3D`, and allows selecting nodes. **Apply To Selected** and
**Insert Chest Helper + Apply** use the angles from the settings window for
one-shot tests. **Insert Chest Helper + Apply** inserts the helper above the
selected node — or the configured rotation bone when nothing usable is
selected — and persists that bone name to the global settings file. The debug
test remains active when the debugger closes and can
be restored after reopening it. UI actions run on the game thread. Inserted
nodes are intentionally retained for process lifetime to avoid cross-heap
destruction during scene-tree teardown.

## Debug logging and global settings

The global debug logging flag is stored in `Data\F4SE\Plugins\refined_zoom.json`
and toggled by **Debug logging** in the framework's Settings section (default:
`false`); it applies immediately. When enabled, the log includes animation
graph events received by the player and sighted-state transitions. Not every
animation graph input is necessarily reported as a player event. While the
viewmodel rotation is active, periodic `RZ frame` lines also report the aim
angles, the root/bone/camera/world rotations (radians), the written helper
rotation, and end-to-end chain checks (`screenDev`, `parentDev`, `rtOrtho`,
`rbOrtho` — all near zero when the rotation chain is healthy). The log file
is `Documents\My Games\Fallout4\F4SE\refined_zoom.log`.

The same file stores the **Rotation bone** (default `Chest`), the skeleton bone
the viewmodel rotation helper is inserted above. It can be edited in the
framework's Settings section or set by **Insert Chest Helper + Apply** in the
Node Debugger. A bone change requires a save reload or restart to take effect,
because the existing helper node persists in the scene tree.