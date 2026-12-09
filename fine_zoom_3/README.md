# fine_zoom_3

A Fallout 4 F4SE plugin using Dear Modding's CommonLibF4 fork. While aiming through iron
sights, the mouse wheel adjusts the equipped weapon's zoom multiplier. The
plugin logs a bounded snapshot when aiming begins and restores the original
multiplier when aiming ends.

Press F6 to open the PrismaUI node debugger. It scans the first-person scene
tree returned by `player->Get3D(true)`, logs whether it matches
`firstPerson3D`, allows filtering and selecting nodes, and applies a temporary
rotation once when requested. Pitch, yaw, and roll inputs are in degrees,
limited to -180 through 180, and default to +10, +20, and +30 respectively.
The **Insert Chest Helper + Apply** button inserts or reuses a FineZoom3 helper
node immediately above `Chest`; **Apply to selected node** uses the currently
selected scene node. The test remains active when the panel closes and can be
restored after reopening it. The F6 hotkey uses Fallout 4's menu input handler
and keyboard virtual-key code. PrismaUI_F4 must be installed separately.
Restoring a test leaves its helper as an identity pass-through until the
first-person rig is rebuilt. Inserted nodes are intentionally retained for
process lifetime to avoid cross-heap destruction during scene-tree teardown.

The behavior uses a 0.5 multiplier step, a range from the configured minimum
to maximum ratio of the original zoom multiplier, and a minimum supported
multiplier of 3.0. While scoped, model FOV compensation follows FineZoom2's
`model_base_fov` approach using the camera's world FOV and current scope FOV
adjustment. FineZoom3 does not modify the weapon's `cameraOffset.y`. Zoom
adjustments are temporary and are not yet persisted between aiming sessions or
saves.

The current build declares support for Fallout 4 1.10.163 and 1.11.240; both
require in-game validation after the CommonLib migration. Runtime-specific
Address Library IDs are used for each version, and game-data
initialization is queued onto F4SE's game task interface. Use F4SE 0.6.23 or
newer for runtime 1.10.163, and F4SE 0.7.9 or newer for runtime 1.11.240.
Chest helper insertion remains disabled on 1.11.240 until the fork's
children-array vtable binding has been verified for that runtime.

## Build

Requirements: Visual Studio 2022 C++ tools, Git, and XMake 3.0.0 or newer.
PrismaUI_F4 and the appropriate Address Library and F4SE versions must be
installed in Fallout 4. Run these commands from the `fine_zoom_3` directory:

```powershell
git clone --no-checkout https://github.com/Dear-Modding-FO4/commonlibf4.git .deps\commonlibf4
git -C .deps\commonlibf4 checkout --detach 0cf3f59b773dc13662f5e823ff57521ed738867d
git -C .deps\commonlibf4 submodule update --init --recursive
xmake f -m releasedbg -a x64
xmake build
```

The generated plugin is `build\windows\x64\releasedbg\fine_zoom_3.dll`. For
Vortex, stage the mod's Data-root contents under
`C:\Games\Vortex\fallout4\mods\fine_zoom_3`:

```text
fine_zoom_3\
├── F4SE\Plugins\fine_zoom_3.dll
└── PrismaUI_F4\views\FineZoom3\  (copy from ui\FineZoom3)
```

Vortex deploys these folders into Fallout 4's `Data` directory. The release build writes
`fine_zoom_3.log` in the F4SE log directory. The first 16 aiming entries per
game process are logged; later entries are omitted to avoid flooding the log.

CommonLibF4 is statically linked and is licensed GPL-3.0-or-later with
exceptions. Consult its license and exceptions before distributing binaries;
source-distribution obligations apply.
