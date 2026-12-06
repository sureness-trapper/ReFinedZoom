# fine_zoom_3

A minimal Fallout 4 F4SE plugin using standard CommonLibF4. It only reports
the detected runtime in its log; it does not change gameplay.

## Build

Requirements: Visual Studio 2022 C++ tools, CMake 3.21+, and vcpkg with
`VCPKG_ROOT` set to its root directory.

```powershell
cmake --preset vs2022
cmake --build --preset release
```

The generated plugin is `build\Release\fine_zoom_3.dll`. Place it in
`Data\F4SE\Plugins` to test it with F4SE. The release build writes
`fine_zoom_3.log` in the F4SE log directory.

CommonLibF4 is fetched at a pinned commit during CMake configuration.
