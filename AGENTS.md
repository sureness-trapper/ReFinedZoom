# AGENTS.md

Guidance for AI coding agents working on this repository.

## Project overview

**ReFined Zoom** is a Fallout 4 F4SE plugin (C++20) providing scroll zoom,
camera positioning, and See Through Scopes (STS) integration, organized around
JSON "profiles" that are matched to the equipped weapon via rules (weapon,
attachments, keywords, power armor, layer/priority).

Key source layout:

- `src/main.cpp` — plugin entry points, `F4SEPlugin_Version` compatibility data
- `src/ZoomController.cpp/.h` — game-thread zoom/pose/STS logic, input hooks
- `src/ProfileManager.cpp` — profile matching, activation, UI command processing
- `src/Settings.cpp`, `src/SettingsIO.cpp`, `src/Settings.h` — profile state,
  JSON read/write, validation
- `src/SettingsUI.cpp` — render-thread ImGui UI (profiles tab, rules, settings)
- `src/PluginUI.cpp`, `src/PluginUIInternal.h` — UI state shared across threads,
  command queue, framework window registration
- `src/CameraOffset.cpp/.h` — sighted camera offset manipulation
- `src/Rotation.cpp`, `src/RotationMath.h` — viewmodel rotation helper and its
  frame-conjugation math; `src/NodeDebugger.cpp` — scene node scanner/test UI
- `src/third_party/F4SEMenuFramework.h` — wrapper over the F4SEMenuFramework DLL
- `tests/` — standalone unit tests (`settings_tests` target)
- `.deps/commonlibf4` — RE/F4SE runtime library (REL, RTTI-based singletons)

## Build, test, deploy

Builds use xmake with session-local cache dirs (adjust the session path):

```powershell
$f='C:\Users\Ken\.copilot\session-state\<session-id>\files'
$env:XMAKE_GLOBALDIR="$f\xmake-global"; $env:XMAKE_PKG_CACHEDIR="$f\xmake-packages"
& "$f\xmake.exe" build -y refined_zoom settings_tests
```

Run tests (filter output):

```powershell
& 'build\windows\x64\releasedbg\settings_tests.exe' 2>&1 | Select-String 'check failed|PASSED|FAILED'
```

Deploy to the game (requires the game to be closed):

```powershell
Copy-Item 'build\windows\x64\releasedbg\refined_zoom.dll' `
  'c:\games\steam\steamapps\common\Fallout 4\Data\F4SE\plugins\refined_zoom.dll' -Force
```

There are six test suites: aim pose/camera offset, profile matching/zoom
memory, settings validation/JSON, runtime helper behavior, profile
persistence/debug logging, and rotation frame math. All must pass before
committing.

## Threading model

- **Game thread:** `ZoomController::PerFrameUpdate()` drives zoom/pose/STS and
  calls `PluginUI::ProcessPending()` to drain queued UI commands.
- **Render thread:** F4SEMenuFramework calls `RenderSettingsWindow` each frame
  while the window is open.
- Shared state crosses the boundary through `g_uiMutex`-protected snapshots
  (`g_uiProfiles`, `g_uiSettings`, `g_uiWeaponHasZoomData`, ...) and a command
  queue (`QueueCommand` / `ProcessPendingCommands`). Never touch game-thread
  state directly from render code; queue a command instead.
- The command queue is gated by the `g_hasPendingCommands` atomic so the game
  thread never locks `g_uiMutex` on frames with nothing queued. Route new
  command producers through `QueueCommand` (it sets the flag and schedules an
  F4SE task that drains the queue); pushing to `g_commands` directly will stall
  until the next unrelated command.

## F4SEMenuFramework gotchas

- The framework **stops calling a window's render function while it is closed**.
  `Begin()` therefore never reports false, and open/close transitions cannot be
  detected inside render code via state resets. Use `ImGuiMCP::IsWindowAppearing()`
  for "first frame after open" logic (this is how the "For current weapon"
  checkbox auto-evaluates).
- The plugin window is toggled by writing `g_settingsWindow->IsOpen` directly
  (F6 hotkey, buttons), which bypasses `WindowManager::Open()/Close()`, so the
  framework's `kOpenMenu`/`kCloseMenu` events never fire for it.
- `logger::debug` output only appears when the in-UI "Debug logging" checkbox is
  on. Use `logger::info` for diagnostics that must always appear in
  `Documents\My Games\Fallout4\F4SE\refined_zoom.log`.

## C++ / codebase lessons

- Use `form->As<T>()` rather than casting a polymorphic base through `void*`.
- `RE::NiMatrix3::entry` is indexed `[column][row]`; the library's
  `operator*` is the standard matrix product only under that layout. A
  hand-rolled row-major `Multiply` silently composed every product in reverse
  order — that was the rotation-frame bug. Compose with `operator*`; the
  `RotationX/Y/Z` builders in `src/RotationMath.h` are pinned by vector tests
  in `tests/RotationMathTests.cpp` (keep them when touching the builders).
  `NiMatrix3::ToEulerAngles*` report radians.
- Viewmodel rotation is frame-conjugated per frame: `UpdateHelperRotation`
  (src/Rotation.cpp) writes `Kᵀ·R·K·B` (K = rootWorldᵀ·boneWorld, both from
  `GetWorldRotate()`) to the `RefinedZoom_ChestHelper` node inserted above the
  configured bone, so root-frame aim angles land camera-aligned on the weapon.
  Profile pitch/yaw/roll drive the helper's X/Z/Y axes respectively in the
  root frame; the only AimPose→RotationAngles conversion is `AimPoseAngles`
  (src/PluginUIInternal.h), shared by the live rotation path and the
  NodeDebugger test path — route new conversions through it. `AddRotation`
  composes `Rx(pitch)·Rz(yaw)·Ry(roll)` — applied roll → yaw → pitch, so
  roll cants first and never drags the yawed aim axis (the aim direction is
  invariant under roll; pinned by tests/RotationMathTests.cpp).
  The world-space delta `rootWorld·R·rootWorldᵀ` is independent of bone
  animation. Both the per-frame cadence and the live reads are required: the
  aim pose eases in over time (a one-time write freezes a mid-transition
  value) and the parent bone animates. `Get3D(true)`'s world rotation matches
  `cameraRoot`'s in game (verified via the `RZ frame` debug log, which also
  carries end-to-end chain checks: `screenDev`, `parentDev`, `rtOrtho`,
  `rbOrtho` — all ≈ 0 when the chain is healthy).
- Profile names become JSON filenames under `Data\F4SE\Plugins\refined_zoom\`.
  `ValidProfileName` (Settings.h) restricts characters accordingly; keep it in
  sync with anything that generates names (e.g. `NextProfileNameFor`).
- Invalid profile files are skipped with a log message, not fatal — preserve
  this resilience when touching cache loading.
- `Data\F4SE\Plugins\refined_zoom.json` is a `GlobalConfig` (`debugLogging` +
  mandatory `rotationBone`); a missing `rotationBone` fails the whole read and
  leaves settings unchanged until the file is regenerated. Changing the
  rotation bone while a `REFINED_ZOOM_ChestHelper` already exists in the scene
  tree requires a save reload or restart — the stale helper persists.
- The `Cannot subscribe to player inventory changes` warning right after a game
  load is transient, not a failure: `BindInventoryEvents` (ProfileManager.cpp)
  runs while the save is still loading, before `player->inventoryList` exists.
  The bind is retried automatically on the next weapon refresh (`ProcessWeaponEvents`).
- When no profile matches, `PerFrameUpdate` returns early (compatibility mode):
  the mod must not modify camera/FOV/STS behavior without an active profile.
  `HandleZoomStep` (src/ZoomController.cpp) repeats that guard, because zoom-step
  inputs bypass `PerFrameUpdate`: the wheel handler (`WheelInputHandler`,
  registered with MenuControls) calls it synchronously on input events, and UI
  key presses arrive via the command queue drained in `ProcessPending` before
  the early return. Route any new zoom-step input through `HandleZoomStep` so
  it stays gated.
- `seeThroughScopes: true` means the mod ALLOWS STS (default, non-interfering);
  `false` actively blocks it. Don't invert this.
- Weapon rules with an empty weapon match any weapon; missing ESPs simply fail
  to match (silent, by design).
- `ZoomUpdateHandler::PerFrameUpdate` runs on the game thread every frame; keep
  its idle path to cheap flag checks. Queries like `GetForegroundWindow()` or
  `F4SEMenuFramework::IsAnyBlockingWindowOpened()` are not free — guard them
  behind the state that actually needs them (e.g. `UpdateZoomRepeats` checks
  for an active repeat first).

## ImGuiMCP wrapper quirks

- `GetContentRegionAvail(ImVec2*)` takes a pointer only.
- `PushTextWrapPos` is ignored for `BulletText` inside tree nodes.
- Zero-size child windows don't work inside `BeginPopupModal`.
- `BeginPopupModal` works fine.

## Conventions

- Commits include the trailer:
  `Co-authored-by: Copilot <223556219+Copilot@users.noreply.github.com>`
- Keep changes surgical; run the full `settings_tests` suite before committing.
- Update `README.md` when user-facing behavior changes.
- Version compatibility is declared in `src/main.cpp`
  (`kLegacyRuntime`/`kCurrentRuntime` in `F4SEPlugin_Version`). The mod uses no
  Address Library IDs, so adding runtimes is feasible but should be verified in
  game one at a time.
- The mod version has a single source of truth: `local version` at the top of
  `xmake.lua`. It feeds both `set_version` and the `REFINED_ZOOM_VERSION`
  compiler define consumed via `src/Version.h` (shown in the settings window
  footer and the load log line). To bump the version, edit only that line in
  `xmake.lua`; never hardcode the version string in C++.