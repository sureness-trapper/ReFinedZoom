# fine_zoom_3

A Fallout 4 F4SE plugin using standard CommonLibF4. While aiming through iron
sights, the mouse wheel adjusts the equipped weapon's zoom multiplier. The
plugin logs a bounded snapshot when aiming begins and restores the original
multiplier and camera offset when aiming ends.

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
multiplier of 3.0. The reticle's `cameraOffset.y` uses a baseline-relative
logarithmic fit based on in-game measurements, preserving each weapon's
default zoom multiplier and offset. The fit is clamped to the measured
multiplier range of 1.5 to 50, and the calculated offset is logged on each
wheel change. Zoom adjustments are temporary and are not yet persisted between aiming
sessions or saves.

## Build

Requirements: Visual Studio 2022 C++ tools, CMake 3.21+, vcpkg with
`VCPKG_ROOT` set to its root directory, and PrismaUI_F4 installed in Fallout 4.

```powershell
cmake --preset vs2022
cmake --build --preset release
```

The generated plugin is `build\Release\fine_zoom_3.dll`. For Vortex, stage the
mod's Data-root contents under
`C:\Games\Vortex\fallout4\mods\fine_zoom_3`:

```text
fine_zoom_3\
├── F4SE\Plugins\fine_zoom_3.dll
└── PrismaUI_F4\views\FineZoom3\  (copy from ui\FineZoom3)
```

Vortex deploys these folders into Fallout 4's `Data` directory. The release build writes
`fine_zoom_3.log` in the F4SE log directory. The first 16 aiming entries per
game process are logged; later entries are omitted to avoid flooding the log.

CommonLibF4 is fetched at a pinned commit during CMake configuration.
