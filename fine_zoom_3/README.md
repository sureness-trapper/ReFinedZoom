# fine_zoom_3

A Fallout 4 F4SE plugin using standard CommonLibF4. While aiming through iron
sights, the mouse wheel adjusts the equipped weapon's zoom multiplier. The
plugin logs a bounded snapshot when aiming begins and restores the original
multiplier and camera offset when aiming ends.

The behavior uses a 0.5 multiplier step, a range from the configured minimum
to maximum ratio of the original zoom multiplier, and a minimum supported
multiplier of 3.0. The reticle's `cameraOffset.y` uses a baseline-relative
logarithmic fit based on in-game measurements, preserving each weapon's
default zoom multiplier and offset. The fit is clamped to the measured
multiplier range of 1.5 to 50, and the calculated offset is logged on each
wheel change. Zoom adjustments are temporary and are not yet persisted between aiming
sessions or saves.

## Build

Requirements: Visual Studio 2022 C++ tools, CMake 3.21+, and vcpkg with
`VCPKG_ROOT` set to its root directory.

```powershell
cmake --preset vs2022
cmake --build --preset release
```

The generated plugin is `build\Release\fine_zoom_3.dll`. Place it in
`Data\F4SE\Plugins` to test it with F4SE. The release build writes
`fine_zoom_3.log` in the F4SE log directory. The first 16 aiming entries per
game process are logged; later entries are omitted to avoid flooding the log.

CommonLibF4 is fetched at a pinned commit during CMake configuration.
