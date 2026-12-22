<img src="assets/refined_zoom_nexus_thumbnail.png" alt="ReFined Zoom" width="800">

# ReFined Zoom

A Fallout 4 F4SE plugin expanding upon the unfinished FineZoom2 rewrite. While aiming down sights, the mouse wheel
adjusts the equipped weapon's zoom multiplier. Zoom limits, camera offsets,
rotation, and See Through Scopes behavior are configured per weapon via
JSON **profiles** matched by weapon rules. The static optics compensation is
inspired by Fine Zoom, the original zooming mod.

Requires [F4SE](https://f4se.silverlock.org/) and
[F4SE Menu Framework](https://github.com/DCCStudios/F4SEMenuFramework). Press **F6** in game to open the settings window.

## Features

- Scroll zoom with per-profile min/max limits (relative or absolute)
- Camera offsets (relative or absolute) and camera-aligned yaw/pitch/roll
  rotation with smooth transitions — a patch-free alternative to side-aim
  framework
- Profile matching by weapon, attachments, keywords, power armor, and
  layer/priority
- See Through Scopes integration
- Fine Zoom-style static optics compensation
- Per-profile zoom level memory
- Node debugger for rotation testing

See the [User Guide](docs/USER_GUIDE.md) for full details and the
[JSON Format Reference](docs/JSON_FORMAT.md) for profile file schemas.

## Compatibility

The current build declares support for Fallout 4 1.10.163 and 1.11.240.
Use F4SE 0.6.23 for runtime 1.10.163, and F4SE 0.7.9 for
runtime 1.11.240.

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

## License

ReFined Zoom is released under the GNU General Public License, either version
3 of the License or (at your option) any later version. See [LICENSE](LICENSE).

## Credits

The original [Fine Zoom](https://www.nexusmods.com/fallout4/mods/36350) and [Fine Zoom 2](https://gitlab.com/CyanPhoton/finezoom2) by BLUESHADOW2020. Dear Modding's fork of CommonLibF4 is statically linked and is licensed GPL-3.0-or-later with
exceptions. Consult its license and exceptions before distributing binaries;
source-distribution obligations apply.
F4SE Menu Framework headers by DCCStudios
F4SE by F4SE project