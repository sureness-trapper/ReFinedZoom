# fine_zoom_3

A Fallout 4 F4SE plugin using standard CommonLibF4. It currently logs a
read-only snapshot of equipped-gun zoom data after a save loads or a new game
starts; it does not change gameplay. At most 16 snapshots are written per
game process.

## Build

Requirements: Visual Studio 2022 C++ tools, CMake 3.21+, and vcpkg with
`VCPKG_ROOT` set to its root directory.

```powershell
cmake --preset vs2022
cmake --build --preset release
```

The generated plugin is `build\Release\fine_zoom_3.dll`. Place it in
`Data\F4SE\Plugins` to test it with F4SE. The release build writes
`fine_zoom_3.log` in the F4SE log directory. Load a save or start a new game
to write a snapshot. Snapshots include the equipped gun's form ID, zoom form
ID, multiplier, overlay and camera offset, and sighted-transition duration.

CommonLibF4 is fetched at a pinned commit during CMake configuration.
