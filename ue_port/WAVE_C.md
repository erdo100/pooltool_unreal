# Wave C: layout, interfaces and file ownership

B1 built the Unreal skeleton so that the fourteen packages of wave C can each work in
their own git worktree at the same time without editing each other's files. This file
says where everything is, which headers are frozen, how a package plugs in, which files
each package owns, and the rules for building, testing and locking. The protocol stays in
`ue_port/CONTRACT.md`; the plan in `plan/unreal_port_plan.html`; B1's report with the
measurements in `plan/wave-b/B1.md`.

Read first: this file, `ue_port/CONTRACT.md` sections 2 to 4, your package's section
below, and the frozen headers you call (`ue/PoolToolUE/Source/PoolToolUE/Public/...`).

**Status after wave D1 (integration):** all fourteen wave C branches are merged into
`unreal`, the packages are wired to each other (section 7, "Wiring"), and the game, the
viewer and the frame export run end to end with the real ptserver. What D1 merged,
changed and measured is in `plan/wave-d/D1.md`; the wave C reports stay in
`plan/wave-c/<ID>.md` (C10 wrote none). This file stays the reference for commands,
locks, layout and ownership; the "Frozen" rule of section 7 applied to wave C and is
relaxed now: a change to another package's API goes through the integrator and is noted
in section 9.

**Status after wave D (polish, D2 to D4 and D-merge):** D2 relit the level in physical
units with a room and finer materials, D3 added the sounds of a shot, D4 contact shadows and
the snooker pocket baskets; all three are merged into `unreal` with the settings page's audio
part, and the game, the viewer and the frame export ran end to end again. The package
reports: `plan/wave-d/D2.md`, `D3.md`, `D4.md`; the whole wave, with the frame times at a
real 1920 x 1080, the first-frame GPU crashes and the open points for wave E, in
`plan/wave-d/SUMMARY.md`.

**Status after wave E4 (hardening):** the review findings of E1 to E3 are fixed or answered
(the table is in E4's result), the tests E3 asked for exist, and the tools fail when
something did not run: `run_tests.ps1` uses the checkout's venv by default and fails on
skipped tests, `screenshot.ps1` fails when an autoplay failed, `autoplay_check.py` plays one
checked game per game type, `package.ps1`'s smoke test renders from the main menu. The
protocol changed in two places that are compatible with every client in this repository
(CONTRACT.md 2): web pages are refused at the handshake, and the server keeps pooltool's
settings in a folder of its own.

---

## 1. Commands (PowerShell, from the worktree root)

| Command | What |
|---|---|
| `ue\tools\build.ps1` | Build the editor target (`-Target Game` for `PoolToolUE.exe`, `-Clean` to rebuild). Takes a `ue-build` slot. Clean build of a fresh worktree about 100 s, an edited .cpp about 5 s, nothing to do about 2 s. |
| `ue\tools\run_tests.ps1 [-Filter PoolToolUE.<Area>] [-NoBuild]` | Builds, then runs the automation tests headless (`-nullrhi`, no window, no GPU, no Python); prints failures; exit 0 pass, 1 fail, 2 crash/no tests, 3 lock or build failed. About 15 s for the tests (35 s on the first run in a fresh worktree: the asset registry is scanned once). |
| `ue\tools\run_tests.ps1 -Gpu [-Filter PoolToolGpu.<Area>]` | The rendering tests (`PoolToolGpu.*`): editor with `-RenderOffscreen`, also takes the `gpu` lock. |
| `ue\tools\run_tests.ps1 -Python venv` (or `-Python <python.exe>`) | Also runs C1's server tests (`PoolToolUE.Link.Server.*`) against the real ptserver (sets `POOLTOOL_PYTHON` for the editor). **Since wave E the default when the checkout has a `.venv`**; `-NoPython` runs without. A test that cannot run warns with `skipped: ...`, and such a warning fails the run unless `-AllowSkip` (a worktree without `.venv`: `-NoPython -AllowSkip`); `skipped: no Content/` (`PoolToolUE.Assets.Paths` without built assets) fails only with `-RequireContent`. About 26 s of tests instead of 16. |
| `ue\tools\editor_python.ps1 -Script <file.py> [-Mode Editor] [-Gpu] [-Map /Game/...]` | Run an editor-Python script headless (commandlet by default). `-Mode Editor` runs a ticking editor, which quits when the script returns unless the script calls `unreal.EditorPythonScripting.set_keep_python_script_alive(True)` and later `False` (example: `ue\tools\editor\wait_for_compilation.py`). |
| `ue\tools\rebuild_assets.ps1 [-Clean] [-Only <script>]` | Rebuild every generated asset: `Scripts\import_*.py`, then `Scripts\build_*.py`. Run it once in a fresh worktree before anything needs `Content/` (the level, tables, balls), and after every merge. |
| `ue\tools\prefill_ddc.ps1` | Fill the shared shader cache with an offscreen editor on the default level (`gpu`). Done once by B1; rerun after new materials if you like. |
| `ue\tools\screenshot.ps1 -Out <file.png> [-WaitLog '<text>'] [-GameArgs '<args>'] [-ResX 1280 -ResY 720] [-Count n -IntervalSeconds s] [-ViewTarget PtDefaultCamera]` | Start the game (`-game`, uncooked) offscreen with no window, wait for the ready condition (the log line `-WaitLog`, else the world has begun play; then `-WaitFrames` 30 and `-WaitSeconds` 2, and nothing compiling), write PNG(s) **with the UI** (UMG HUD and menus included), quit; prints the paths, exit 0 when they exist. Passes `-GameArgs` through, e.g. `-GameArgs '-PtMock -PtDemo=Table'` (in-process calls may also end with `-- -PtMock -PtDemo=Table`). Falls back to the level's `PtDefaultCamera` if no package set a view target. Takes `ue-build`, then `gpu`. About 15 to 20 s per run. |
| `ue\tools\screenshot.ps1 -Out <file.png> -WaitLog '[Game] autoplay snapshot' -EachLog -Count <n+2> -WaitSeconds 0 -WaitFrames 2 -TimeoutMinutes 12 -GameArgs '-PtAutoplay=<n> -PtGameType=<TYPE> -PtPython=<python.exe>'` | A whole game without a person (section 7, "Autoplay"), from the main menu, with the real server: `-EachLog` takes the pictures after the first at each further log line with the wait text instead of `-IntervalSeconds` apart (before shot 1, while each shot plays, at the end). 50 to 120 s for 6 shots. Since wave E exit 1 when the log has `[Game] autoplay failed` (the autoplay pads its snapshot lines, so the pictures exist even then). |
| `.venv\Scripts\python.exe ue\tools\autoplay_check.py [--types ...] [--shots 6] [--exe <PoolToolUE.exe>]` | Wave E: one autoplayed game per game type with the real server, offscreen, no pictures (`-PtAutoplayQuit`, which exits with 1 when the autoplay failed); passes when the log says `autoplay done: <TYPE>, <n> shot(s) played`, the pocket games placed a ball in hand, eight-ball called a shot, and the log has no LogPoolTool warning or error and no `DXGI_ERROR`. Holds `ue-build` and `gpu`. |
| `.venv\Scripts\python.exe ue\tools\viewer_check.py` | `pt.show(..., backend="unreal")` end to end: a three-cushion shot and a MultiSystem (parallel mode), photographed offscreen (`--interactive` opens a window for a person instead). Run from the checkout root with `PYTHONNOUSERSITE=1`; holds `ue-build` and `gpu`. |
| `.venv\Scripts\python.exe ue\tools\export_check.py` | `ptserver.frames.export_frames` into every format, read back and compared; holds `ue-build` and `gpu`. Both scripts use `ue\tools\pt_unreal.py` (engine, project, offscreen and screenshot arguments, locks) and take `--exe <PoolToolUE.exe>` (wave E; or `POOLTOOL_UNREAL_EXE`) to start a packaged game instead of the project. |
| `ue\tools\package.ps1 [-SkipAssets] [-SmokeOnly] [-SmokeGameType <TYPE>] [-SmokeShots <n>] [-SmokeHeadless]` | C10: the bundled Python runtime (`ue\packaging\`), the game target, BuildCookRun, the runtime next to `PoolToolUE.exe`, its check, the numba warm-up, and a smoke test (the packaged game plays autoplayed shots with the bundled server). Since wave E the smoke test renders offscreen from the main menu (holds `gpu` for it; `-SmokeHeadless`: wave D's `-nullrhi` run), photographs the menu and fails on an almost empty picture, on any LogPoolTool warning (but a short allow-list) or error, and on `DXGI_ERROR`. About 3.5 min with `-SkipAssets`; output `ue\PoolToolUE\Packaged\Windows\` (1.4 GB, ignored by git). |
| `python ue\packaging\check_packaged.py [--types ...] [--shots n] [--launches n] [--keep]` | Wave E5: the packaged game from a copy outside the repository: an autoplayed game per game type (cold and second start), then repeated launches to count first-frame crashes. Holds `gpu`. |
| `.venv\Scripts\python.exe ue\packaging\run_tool_checks.py --exe <PoolToolUE.exe>` | Wave E5: `viewer_check.py` and `export_check.py` with a packaged game (`--exe`). |
| `ue\PoolToolCore\build_tests.cmd` | PoolToolCore's own tests (MSVC, no Unreal), with fixtures written by the venv's ptserver. |
| `ue\tools\lock.ps1 status` / `clean` / `run -Pool gpu -- <cmd>` / `acquire` / `release` | The locks (section 3). |
| `python ue\tools\make_protocol_samples.py` | Rewrites `ue\fixtures\protocol\` from a live ptserver (venv Python, `PYTHONPATH` = repo root). |

The engine is found through the registry (UE 5.8), else `C:\Program Files\Epic Games\UE_5.8`;
`POOLTOOL_UE_ENGINE` overrides. Logs: `ue\PoolToolUE\Saved\Logs\tools\`, test reports
`ue\PoolToolUE\Saved\Automation\<time>-<pid>\` (both ignored by git).

**Never call `Build.bat`, `RunUBT.bat` or the editor directly for builds and tests.**
`Build.bat` holds one lock file in `%TMP%` for the whole build, which serializes every
build on the machine; `build.ps1` starts UnrealBuildTool itself with the right flags
(`-NoMutex -NoUBA -UBADisableRemote`, a staggered start, fixed per-worktree paths).

## 2. Worktrees

- One worktree and one branch per package, from `unreal`; only the integrator merges.
- A fresh worktree has no `Binaries/`, `Intermediate/`, `Saved/` or `Content/`: run
  `ue\tools\build.ps1` (about 100 s), and `ue\tools\rebuild_assets.ps1` before you need
  the level or other assets (tests must not need them, section 6).
- Never open the editor UI in a worktree while a build of the same worktree runs (Live
  Coding blocks the build). The tools pass `-NoLiveCoding`.
- `plan/references/` (the carom table style photos) is not in git; C3 reads it from the main
  checkout, whose path its package prompt gives.
- A worktree with a `.venv` junction: remove the junction with `rmdir` before removing the
  worktree (the plan's rule).

## 3. Locks (`ue\tools\lock.ps1`, functions in `lock_lib.ps1`)

| Pool | Slots | Who takes it |
|---|---|---|
| `ue-build` | 3 | `build.ps1`, `run_tests.ps1`, `editor_python.ps1`, `rebuild_assets.ps1` (per script), `prefill_ddc.ps1`, `screenshot.ps1`: anything that compiles or runs an editor or game |
| `gpu` | 1 | anything that renders: `run_tests.ps1 -Gpu`, `editor_python.ps1 -Gpu`, `screenshot.ps1`, a game or editor with a window or `-RenderOffscreen`, frame export, the prefill |
| `ubt-start` | 1 | internal: the first 3 s of each UnrealBuildTool start (`build.ps1`) |

- Locks live in `%LOCALAPPDATA%\pooltool_unreal\locks\<pool>\slot<k>` and are shared by all
  worktrees. A slot is taken by an atomic directory rename; a slot whose holder process is
  gone is reclaimed automatically.
- **Always `ue-build` before `gpu`** (every tool does), so two tools never deadlock.
- The tools take their locks themselves. To hold a lock across several tool calls (e.g.
  start the game with a window, take screenshots, stop it):
  `$slot = ue\tools\lock.ps1 acquire -Pool gpu -HolderPid <pid of the game>` (or
  `-LeaseSeconds 1800`), then `ue\tools\lock.ps1 release -Slot $slot`. Inside a tool call,
  `ue\tools\lock.ps1 run -Pool gpu -- <command>` holds it for one command.
- Scripts dot-source `lock_lib.ps1`, never `lock.ps1` (its parameters would overwrite the
  caller's variables).

## 4. Project layout and world frame

```
ue/PoolToolUE/
  PoolToolUE.uproject          plugins: EnhancedInput, ProceduralMeshComponent, GeometryScripting,
                               Interchange (glTF), PythonScriptPlugin, EditorScriptingUtilities
  Config/DefaultEngine.ini     maps, game mode, user settings class, renderer, shared DDC
  Config/DefaultGame.ini       project settings; packaging section is C10's
  Config/DefaultInput.ini      C8's
  Scripts/                     editor Python that makes every asset (section 5)
  Source/PoolToolUE.Target.cs, PoolToolUEEditor.Target.cs
  Source/PoolToolUE/           runtime module (every package)
    PoolToolUE.Build.cs        all wave C dependencies already listed
    Public/<Area>/, Private/<Area>/, Private/<Area>/Tests/
  Source/PoolToolUEEditor/     editor module (asset helpers, commandlets): Private/<Area>/
ue/PoolToolCore/               engine-independent C++ (A4), compiled into PoolToolUE from there
ue/fixtures/                   golden shots (A3) and protocol/ (messages, mock data)
ue/tools/                      the tools of section 1
```

**World frame (all packages):** pooltool's origin is the world origin, so
`PtUnits::ToUnrealLocation(p)` is a world location. The cloth is at Z = 0; pooltool's x
runs along Unreal's Y, y along X (CONTRACT.md 4.4). The floor is at Z = -100 * height
(-70.8 cm for every pooltool table). The level holds `PtTableAnchor` at the origin,
`PtFloor`, `PtLamp`, `PtFill`, `PtSkyLight`, `PtExposure` and `PtDefaultCamera` (all with
a tag of the same name, `Scripts/build_level.py`). C3's `SpawnTable` moves `PtFloor` to the
table's floor and `PtLamp` (the rect light) over the table's centre, just under the lamp
mesh at `lights_height` (for a model table, which has no lamp mesh, at `lights_height`);
C5 hides the lamp mesh while its camera is above it (wave D).

Since D2 the light is physical: `PtLamp` a 9000 lm rect light, `PtFill` a soft 40000 lm rect
light from the long side, `PtSkyLight` a little ambient, and `PtExposure` a manual exposure
of EV100 8.3 (no eye adaptation, so the game and the frame export agree). The room is
`PtWallFar`, `PtWallNear`, `PtWallLeft`, `PtWallRight` (solid boxes, 12 m x 10 m inside)
and `PtCeiling` (a plane the top view sees through), all tagged `PtRoom` (C7's "Room"
setting hides them). A camera more than about 6 m from the table sees a wall's outside.

**Modes:** `-PtMode=game|viewer|export` (`PtLaunch::GetMode()`). Game mode is wired by C9,
viewer mode by C13, export mode by C14. `-PtMock` replaces the server by `FPtMockLink`.
Without `-PtMock`, game mode starts `python -m ptserver` itself (C1): the Python from
`-PtPython=<python.exe>`, else `PtRuntimePaths` (the checkout's `.venv`, or the packaged
runtime). A worktree has no `.venv`: without `-PtPython` the link logs `[Link] no Python
at ...` and fails, so demos keep `-PtMock`.

## 5. Assets

- Every `.uasset`/`.umap` is made by an editor-Python script in `ue/PoolToolUE/Scripts/`.
  `Content/` is not in git (`.gitignore`); `rebuild_assets.ps1` rebuilds it after every
  merge, in a fresh worktree and before packaging. **Nobody edits an asset by hand**, and
  nobody commits one.
- A script is named `import_<area>_<what>.py` (models, textures, materials) or
  `build_<area>_<what>.py` (things that use imported assets); `rebuild_assets.ps1` runs all
  `import_*` then all `build_*`, each in its own headless editor, in name order. A script
  that needs a ticking editor writes `# pt-mode: editor` in its first ten lines, one that
  renders `# pt-gpu`. Each script must run again on top of its own output (replace, do not
  duplicate).
- Commandlet mode has no actor factories: spawn actors by class
  (`EditorActorSubsystem.spawn_actor_from_class`) and set meshes on their components
  (see `build_level.py`).
- Content folders: `/Game/PoolTool/Maps` (integrator), `/Game/PoolTool/Tables`,
  `/Game/PoolTool/Balls`, `/Game/PoolTool/Materials` (C3), `/Game/PoolTool/Cue` (C4),
  `/Game/PoolTool/HUD` (C6), `/Game/PoolTool/Menu` (C7), `/Game/PoolTool/Audio` (D3). Others
  ask the integrator.
- Wave D added `import_audio_sounds.py` (D3: runs `Scripts/audio/synth_sounds.py` with the
  venv Python, since the editor's Python has no numpy, and imports seven `SW_*` sounds),
  `import_pocket_materials.py` (D4: `M_PtContactShadow`) and `build_look_materials.py` (D2:
  re-parents the imported ball, cue and model-table materials to clear coat and sheen).
  `build_level.py` needs `MI_PtFloor`, `MI_PtWall` and `MI_PtCeiling` from
  `import_table_materials.py`, so run all of `rebuild_assets.ps1`, not `-Only build_level`,
  in a fresh worktree.
- C++ loads assets by path (soft references) and must work, degraded and with a warning,
  when they are missing: tests run in worktrees without `Content/`.

## 6. Tests

- Automation tests in `Private/<Area>/Tests/`, named `PoolToolUE.<Area>.<Test>`, flags
  `PtTestFlags` from `Private/Core/Tests/PtTestUtils.h`. They run headless with `-nullrhi`:
  no GPU, no window, no Python server, no `Content/`.
- Use `FPtMockLink` instead of the server, `FPtTestWorld` for a game world with all world
  subsystems (`World->GetSubsystem<...>()`, `TestWorld.Tick(dt)` ticks tickable ones), the
  golden shots through `FPtMockLink::LoadFixtureShot("pool_pot", Shot, Error)`, and
  `PtTest::FixtureDir()`, `PtTest::ReadProtocolSamples`, `PtTest::CompareJson`.
- Tests that need rendering are named `PoolToolGpu.<Area>.<Test>` (so the headless run
  never picks them up) and run with `run_tests.ps1 -Gpu`.
- A package is done when `ue\tools\run_tests.ps1` passes in its worktree (all tests, not
  only its own), its report `plan/wave-c/<ID>.md` is written, and it has committed on its
  branch.

## 7. How a package plugs in

There is no registration: every package's service is a `UWorldSubsystem` (or
`UGameInstanceSubsystem` for the link), which Unreal creates for every world. Callers
reach it with `GetWorld()->GetSubsystem<UPtXxxSubsystem>()`. The stubs exist now, compile,
and do something trivial (store a value, log), so every package can call every other
package's API from day one.

**Frozen means:** the public members B1 declared in a package's headers (the API other
packages call) keep their names, parameters and meaning. The owner implements them, may
add members, private helpers, more classes and files in its folders. A change to a frozen
member, or to a shared file (section 8), goes into the report under `needs_from_others`
for the integrator.

Rules every subsystem follows:

- World subsystems exist in editor worlds too. Do nothing heavy and spawn nothing in
  `Initialize`; act on calls, or in `OnWorldBeginPlay`. A subsystem that must not exist in
  the editor overrides `DoesSupportWorldType` (Game and PIE; `FPtTestWorld` is Game).
- Delegates are native multicast delegates (no Blueprints). Bind with `AddUObject` and
  unbind in `Deinitialize`.
- Everything runs on the game thread; link callbacks arrive on the game thread, never
  inside the call that caused them (CONTRACT section, `PtLink.h`).
- Protocol structs keep pooltool units; convert with `PtUnits` where values meet the scene.
- Log to `LogPoolTool` with an `[Area]` prefix.

**Wiring:** game mode is wired by C9 (it binds C7's, C8's, C11's, C12's and the link's
events and calls C2 to C6); viewer mode by C13; export mode by C14. The other packages
expose APIs and do not bind to each other, with three exceptions: C8 calls C5 (camera
input, and since wave D `SetCueElevation`) and C4 (`GetMinimumElevation`); C11 and C12 bind
C8's pointer and confirm events (C12 also Esc) while they are active.

Added in wave D (D1), all through the integrator:

- C9 binds C8's added events: g, c, q in Aim (`OnRequestBallInHand`, `OnRequestCallShot`,
  `OnRequestPickBall`) enter that phase when the state allows it; releasing that key
  (`OnRequestLeave`) goes back to aiming (a placement in flight wins); a in Watch
  (`OnRequestAim`) ends the playback; `OnScrub` seeks; `OnCueVisibilityChanged` hides the
  cue in the view as pooltool does; `OnStrokeDraw` draws the cue back (C4's new
  `SetDrawBack`). `OnUndoShot` stays unbound (no protocol message).
- Esc in a call shot: C12 steps back from the pocket to the ball, and at the ball stage
  broadcasts its new `OnBackOut`, on which C9 opens the pause menu.
- C9 (and C13) give C3 the saved carom style and cloth before `SpawnTable`
  (`UPtUserSettings::ApplyCaromLook`); the settings keep C3's style id and cloth name.
- C9 shows why a game ended or did not start in the main menu (C7's new `SetNotice`).
- C13 binds C8's `OnToggleParallel` (Enter) and `OnScrub`.
- C5 hides the table's lamp mesh while its camera is above it (C3's request).

Added in wave D (D3): `UPtAudioSubsystem` (`Audio/`) listens to C2's new `OnStarted`, which
`Play` broadcasts with the shot (not `PlayMany`), builds the shot's sound schedule from its
events and follows `UPtPlaybackSubsystem::GetTime()` on its tick, so pause, speed, seek and
rewind need no calls and C9 no wiring. The settings page (C7) has an Audio part bound to
`PtAudio::IsEnabled/SetEnabled` and `GetMasterVolume/SetMasterVolume`
(`Audio/PtAudioSettings.h`, stored in `GameUserSettings.ini` `[PoolToolAudio]`).
D4's contact shadow follows each ball by itself (`APtBallActor`'s `TransformUpdated`), so
nobody calls it either.

**Autoplay (wave D).** `-PtAutoplay=<n>` (game mode; `-PtAutoplayDelay=<s>`, default 1;
`-PtAutoplayQuit`) plays n strokes without a person through the packages a player uses:
from the main menu (C7's setup page and start; `-PtGameType=` chooses the type) or in the
`-PtDemo=Game` game; ball in hand through C11 (`Confirm` where `Begin` put the ball, then
elsewhere if refused), calls through C12 (`HoverAt` and `Confirm` on the ball nearest the
cue ball and its nearest pocket), picks through C12, strokes through C8's `SetStroke` and
C9's `Shoot` (shots 2, 5, 8, ... aim away from every ball: a foul in the pocket games, so
ball in hand follows). It logs `[Game] autoplay shot <k>: ...` per shot, `[Game] autoplay
snapshot: ...` before shot 1, once while each shot plays and at the end (padded to n + 2
lines, for `screenshot.ps1 -EachLog -Count <n+2>`), and `[Game] autoplay done: ...`.

**Demos (showing a package before C9 wires the game).** A package that has something to
look at gives its own demo scene behind `-PtDemo=<Area>` (the area folder name). The demos
that exist after wave C: `Core`, `Table` (options in `PtTableSubsystem.h`), `Cue`,
`Camera`, `HUD`, `Menu`, `Input` (a self-check of the real input path), `BallInHand`,
`Viewer` (with `-PtMock -PtMode=viewer`), and `Game` (C9: `-PtDemo=Game
-PtGameType=<GAMETYPE>` starts that game at once, without the menu, and logs `[Game] demo
ready` at its first aim; with `-PtMock` or with the real server). C14's export is
exercised with `-PtMock -PtMode=export` (the mock requests pool_pot) and its GPU tests.
Added in wave D: `-PtDemoFrontLight` in the table and pocket demos (D2: a light from the
camera's side, no shadows, to see the base of the table or into a pocket, which the level's
lamp leaves dark; without it the demos show the level's light only). `Pocket` (D4, `Private/Table/PtPocketDemo.h` lists the options): a golden
shot (`-PtDemoShot=pool_pot|snooker_pot|pool_off_table`) played on its table, seeked to
chosen times (`-PtDemoTimes=`), a camera at the pocket, over the flight or following the
highest ball (`-PtDemoView=pocket|low|wide|flight|top|air`, `-PtDemoCam=`), one
`[Pocket] frame <n> t=<time>` log line per picture: `screenshot.ps1 -WaitLog '[Pocket]
frame' -EachLog -Count <n> -WaitSeconds 0 -WaitFrames 2 -GameArgs '-PtMock -PtDemo=Pocket
...'`.

- Its subsystem overrides `OnWorldBeginPlay(UWorld&)`, returns unless
  `World.IsGameWorld()` and the command line has `-PtDemo=<Area>`
  (`FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo)`), then builds the scene
  itself, with sample data: C3 a table and balls (a state from the mock or a golden shot),
  C4 the cue at a ball, C5 its camera on that, C6 the HUD with sample values, C7 a menu,
  C13 the viewer with `-PtMock -PtMode=viewer`. It may call other packages' frozen APIs (their
  stubs do nothing until they land) and uses `FPtMockLink` or the fixtures, never a server.
- When the scene is complete it logs exactly `[<Area>] demo ready` (to `LogPoolTool`).
- `ue\tools\screenshot.ps1 -Out <file.png> -WaitLog '[<Area>] demo ready' -GameArgs
  '-PtMock -PtDemo=<Area>'` then takes the picture. A demo that sets its own camera does so
  in the same `OnWorldBeginPlay`; screenshot.ps1 falls back to `PtDefaultCamera` only when
  no view target was set.
- The skeleton's own demo is `-PtDemo=Core` (`Private/Mock/PtMockDemo.*`): a UMG panel built
  in C++ in `RebuildWidget`, the pattern for C6 and C7 (no widget assets).
- A demo changes nothing when `-PtDemo` names another area, and never runs in editor
  worlds or tests.

**Frame-time probe (D2, `Private/Perf/PtPerfSubsystem.*`).** `-PtPerf=<seconds per window>`
with `-PtPerfWindows=<n>` (default 1), `-PtPerfWarmup=<s>` (default 10), `-PtQuality=<0..4>` (the
scalability level to measure at) and `-PtPerfQuit` (quit after the last window), in any mode
or demo: lifts the frame cap while it measures and logs per window `[Perf] quality <q>:
<fps> fps (frame <ms> avg, <ms> max, 1% low <fps>), gpu <ms>, game thread <ms>, render
thread <ms>` and `[Perf] done` after the last. Inactive without `-PtPerf`. Run it with
`screenshot.ps1 -WaitLog '[Perf] done' -Count 1` (offscreen, holds the locks; a picture
taken during a window stalls a frame inside it) and read the lines from its log. D2's
numbers in `plan/wave-d/D2.md` were taken at 888 x 500, before `screenshot.ps1` passed
`-ForceRes` (section 10); at a real 1920 x 1080 the game ran at 67 to 71 fps at Epic and
121 to 142 fps at High, GPU-bound (D-merge). Wave E4 set two Epic values to High's in
`Config/DefaultScalability.ini` (Lumen reflections at half resolution, 4 shadow rays for
the rect lights: about 1.5 ms of GPU time back, no visible change; the file has the
numbers) and `r.Lumen.AsyncCompute=0` in `DefaultEngine.ini` (a guard against wave D's
first-frame GPU hang, 0.2 to 0.45 ms). A probe's absolute numbers drift by up to 2 ms with
the GPU's temperature: compare settings in alternating runs (`-dpcvars=<cvar>=<value>`
gives a run another value).

## 8. Shared files (owner: the integrator)

Wave C packages do not edit these; they ask in their report (`needs_from_others`):

- `ue/PoolToolUE/PoolToolUE.uproject`, `Source/*.Target.cs`, `Source/PoolToolUE/PoolToolUE.Build.cs`,
  `Source/PoolToolUEEditor/PoolToolUEEditor.Build.cs`, `PoolToolUEEditorModule.cpp`, `PtEditorLibrary.*`
- `Config/DefaultEngine.ini`; `Config/DefaultGame.ini` except C10's packaging section
- `Source/PoolToolUE/Public/Core/**`, `Private/Core/**` (with `Tests/PtTestUtils.*`),
  `Public/Mock/**`, `Private/Mock/**`, `Private/PoolToolUEModule.cpp`
- `ue/tools/**` (except files C10 adds, below), `ue/fixtures/**`, `ue/PoolToolCore/**`
- `ue/PoolToolUE/Scripts/build_level.py`
- `ue_port/CONTRACT.md`, `ue_port/WAVE_C.md`, `ptserver/**`, `pooltool/**`, `tests/**`

**Frozen core headers** (`Public/Core/`): `PtProtocol.h` (every message and common type,
with all optional fields of CONTRACT.md), `PtUnits.h`, `PtTrajectory.h`, `PtImageFrame.h`,
`PtLink.h` (`IPtLink`, `FPtShotData`, `TPtReply`, `FPtLinkOptions`, `PtLinkError`),
`PtLaunch.h` (command line, repository and fixture paths), `PtTypes.h` (`FPtStroke`,
`EPtGamePhase`, `EPtInputMode`, `EPtCameraMode`, `FPtHudElements`, `FPtGameplaySettings`,
`FPtGraphicsSettings`), `PtLog.h`. `Public/Mock/PtMockLink.h`.

## 9. The packages

Each package owns `Source/PoolToolUE/Public/<Area>/**` and `Private/<Area>/**` (with its tests in
`Private/<Area>/Tests/`), optionally `Source/PoolToolUEEditor/Private/<Area>/**`, its
`Scripts/import_<area>_*.py` / `build_<area>_*.py`, and its report `plan/wave-c/<ID>.md`.
"Frozen API" lists what B1 declared and others call. GPU: whether the package needs the
`gpu` lock for its own checks (its unit tests never do).

**Screenshots** ("screenshots only" below: C3, C4, C5, C6, C7, C13): take them with
`ue\tools\screenshot.ps1` from the package's demo (section 7, `-PtDemo=<Area>`, waiting for
`[<Area>] demo ready`); it holds the locks itself. Write the PNGs outside the repository
or under `ue\PoolToolUE\Saved\Screenshots\<ID>\` (ignored by git), name them in the report,
and do not commit them.

| ID | Area folders | Frozen API (header) | Calls | GPU |
|---|---|---|---|---|
| C1 link | `Link/` | `UPtLinkSubsystem` (`Get`, `GetLink`, `GetLinkRef`, `SetLink`, `IsMock`), `PtCreateWebSocketLink()` | C10 `PtRuntimePaths` | no |
| C2 player | `Playback/` | `UPtPlaybackSubsystem` (`Play`, `PlayMany`, `Stop`, `SetPaused`, `IsPaused`, `IsPlaying`, `HasShot`, `SetSpeed`, `GetSpeed`, `Seek`, `Rewind`, `GetTime`, `GetEndTime`, `SetAutoAdvance`, `OnFinished`), `FPtPlaybackItem` | C3 `FindBall` | no |
| C3 tables, balls | `Table/` (+ editor `Private/Table/`) | `UPtTableSubsystem` (`SpawnTable`, `GetTable`, `GetGeometry`, `ClearTable`, `SyncBalls`, `SpawnShotBalls`, `FindBall`, `GetBalls`, `ClearBalls`, `GetCaromStyles`, `SetCaromStyle`); `APtTableActor` (`TableName`, `Geometry`, `GetPlayingSurface`, `GetPocketLocations`); `APtBallActor` (`SetBall`, `GetBallId`, `Group`, `GetRadiusCm`, `SetOnTable`) | none | screenshots only |
| C4 cue | `Cue/` | `UPtCueSubsystem` (`GetCue`, `SetStroke`, `SetCueVisible`, `PlayStrike`, `SetCueCollisionEnabled`, `IsCueCollisionEnabled`, `GetMinimumElevation`); class `APtCueActor` | C3 | screenshots only |
| C5 cameras | `Camera/` | `UPtCameraSubsystem` (`SetMode`, `GetMode`, `ApplyCamera`, `ApplyDefaultView`, `SetFocus`, `SetAimYaw`, `Orbit`, `Zoom`, `Pan`, `MoveFree`, `SaveSlot`, `LoadSlot`, `GetCameraActor`, `GetViewTransform`, `GetFieldOfView`) | C3 | screenshots only |
| C6 HUD | `HUD/` | `UPtHudSubsystem` (`SetHudVisible`, `IsHudVisible`, `SetElements`, `SetStroke`, `SetState`, `AddLogLines`, `SetHelpVisible`, `SetBallInHandHint`, `SetMessage`) | none | screenshots only |
| C7 menus, settings | `Menu/`, `Settings/` | `UPtMenuSubsystem` (`ShowMainMenu`, `ShowGameSetup`, `ShowSettings`, `ShowPauseMenu`, `CloseMenus`, `IsMenuOpen`, `OnStartGame`, `OnResume`, `OnQuitToMenu`, `OnQuitGame`); `UPtUserSettings` (`Get`, `Gameplay`, `Graphics`, `Hud`, `MakeNewGame`, `ApplyPoolToolSettings`) | C1 welcome | screenshots only |
| C8 input | `Input/` + `Config/DefaultInput.ini` | `UPtInputSubsystem` (`SetInputMode`, `GetInputMode`, `GetStroke`, `SetStroke`, `GetPointerOnCloth`, `OnStrokeChanged`, `OnShootRequested`, `OnPointerMoved`, `OnConfirm`, `OnCancel`, `OnNextShot`, `OnPreviousShot`, `OnTogglePause`, `OnRewind`, `OnFaster`, `OnSlower`, `OnToggleHelp`); class `APtPlayerController` | C4, C5 | no |
| C9 game flow | `Game/` | `UPtGameFlowSubsystem` (`GetPhase`, `GetState`, `StartGame`, `Shoot`, `FinishPhase`, `SetPaused`, `IsPaused`, `QuitToMenu`, `OnPhaseChanged`, `OnStateChanged`, `OnShotPlayed`); class `APtGameMode` | everyone | no |
| C10 packaging | `Packaging/`, `ue/packaging/**`, `ue/tools/package.ps1`, `[/Script/UnrealEd.ProjectPackagingSettings]` in `DefaultGame.ini` | `PtRuntimePaths` (`IsPackaged`, `PythonExecutable`, `ServerWorkingDirectory`, `ServerEnvironment`, `NumbaCacheDir`, `SessionDir`, `ServerLogFile`) | none | to run the packaged game |
| C11 ball in hand | `BallInHand/` | `UPtBallInHandSubsystem` (`Begin`, `End`, `IsActive`, `MoveTo`, `Confirm`, `OnPlaced`, `OnFinished`) | C1, C3, C8 | no |
| C12 call shot | `CallShot/` | `UPtCallShotSubsystem` (`BeginCallShot`, `BeginPickBall`, `End`, `IsActive`, `HoverAt`, `Confirm`, `OnCalled`, `OnPicked`) | C1, C3, C8 | no |
| C13 viewer | `Viewer/` | `UPtViewerSubsystem` (`ShowShots`, `Close`, `IsOpen`, `GetCurrentShot`, `GetNumShots`, `NextShot`, `PreviousShot`, `SetParallel`, `IsParallel`) | C1, C2, C3, C5, C6, C8 | screenshots only |
| C14 export | `Export/` | `UPtExportSubsystem` (`RenderFrames`, `IsBusy`) | C1, C2, C3, C5, `PtImageFrame` | **yes** (its render tests, `PoolToolGpu.Export.*`) |

### Notes per package

**C1 link.** Replace the stubs in `Link/`: `PtCreateWebSocketLink()` returns the real
`IPtLink`. WebSockets module (already a dependency), no compression, messages up to
`PtProtocol::MaxMessageBytes`; binary frames after `binary_follows`. Game mode: start
`python -m ptserver --once --log-file <PtRuntimePaths::ServerLogFile> --numba-cache-dir
<PtRuntimePaths::NumbaCacheDir> --session-dir <...>` with `PtRuntimePaths` (venv in a
checkout), read only the `PTSERVER_PORT=` line (30 s), connect, `hello`; on a lost
connection restart and resume with `hello.session` (CONTRACT 3.3, Sessions). Viewer and
export: connect to `-PtServer`, fire `OnShowRequest` / `OnRenderFramesRequest`, answer
with `AnswerShow` / `AnswerRenderFrames` / `AnswerError`; quit Unreal when the connection
closes. `UPtLinkSubsystem` chooses the mock only for `-PtMock`. Test against
`python -m ptserver` (venv) in your own tests if you like (mark them so they skip when
Python is missing); the mock covers the rest.

**C2 player.** Implement playback exactly as CONTRACT 4.3 through `FPtTrajectory::Sample`
(already tested against the golden fixtures in `PoolToolUE.Core.Fixtures.Golden`), world
rotation `PtUnits::WorldRotation(Relative, RotationAtShotStart)`, hide flagged balls
after their last sample, end at `GetEndTime()` (pocket drops may run past `duration`).
Golden tests: play each fixture on actors in `FPtTestWorld` and compare actor transforms
with `.expected.json` (tolerances 0.01 cm, 1 - |dot| <= 1e-4).

**C3 tables and balls.** Pool and snooker tables from pooltool's `.glb` models
(`pooltool/models/table/<model>/`) and every ball set (`pooltool/models/balls/<set>/`)
imported by `Scripts/import_table_*.py` / `import_balls_*.py` through Interchange; check
the models' pocket positions and radii against `FPtTableGeometry::Pockets` (pooltool's
specs) in a test. The carom table (`Geometry.IsProcedural()`) is procedural from
`Geometry.Carom`: exact playing surface and cushion profile, diamonds, cloth, frame, legs
and lamp, parametric (rail and apron profile, legs, materials, cloth colour) so that
style presets switch with `SetCaromStyle`. Three presets follow the reference photos in
the main checkout's `plan/references/table_style_*/` (read their `STYLE.md`): preset names
neutral, no brand names, logos or lettering. Move `PtFloor` to `-100 * height`.

**C4 cue.** The cue model (`pooltool/models/cue/`, `Scripts/import_cue_*.py`), posed from
`FPtStroke` (`PtUnits::YawFromPhi`, elevation theta, contact point a/b on the ball),
stroke animation, and pooltool's CueAvoid (`pooltool/ani/collision.py`) as
`GetMinimumElevation`.

**C5 cameras.** Modes of `EPtCameraMode`, the camera as the player's view target,
`ApplyCamera` for protocol cameras (`fov` horizontal; `up` for straight-down views),
`ApplyDefaultView` for `camera: null`, pooltool's saved slots.

**C6 HUD.** UMG widgets built in C++ (no Blueprints, no widget assets), after
`ue/mockups/hud.html`; elements switchable by `FPtHudElements`.

**C7 menus and settings.** UMG in C++ after `ue/mockups/main_menu.html`, `game_setup.html`,
`settings.html`. Game types and tables from the welcome (`TableGeometries`, `GameDefaults`);
never offer a pocket game on a table without pockets. Settings in `UPtUserSettings`
(GameUserSettings.ini); graphics mapped to Unreal's scalability, frame rate, shadows.

**C8 input.** Enhanced Input actions and mapping contexts created in C++ in
`APtPlayerController` (no assets); aim, elevation (clamped by C4), contact point, power,
stroke; camera controls (C5); pointer on the cloth plane; the events of
`UPtInputSubsystem` per `EPtInputMode`.

**C9 game flow.** The state machine for all five game types (CONTRACT 3.4, Game flow):
menu, `new_game`, table and balls, ball in hand / call shot / pick ball when the state asks,
aim, shoot, watch, next state, game over; pause when the window loses focus; on a lost link
wait for C1's resume. `APtGameMode` is the global default game mode.

**C10 packaging.** `ue\tools\package.ps1` (BuildCookRun of the game target, after
`rebuild_assets.ps1`), a bundled Python runtime with pooltool, ptserver and their
dependencies (no `pip install` into the repo venv), `PtRuntimePaths` for the packaged
layout, the numba cache filled at install time (CONTRACT 2).

**C11 ball in hand.** Move the cue ball with the pointer inside the area of
`state.ball_in_hand` and `state.movable`, show free or blocked, `place_cue_ball` through the
link; the server decides. Test with `FPtMockLink::SetBallInHand`.

**C12 call shot and pick ball.** Choose ball and pocket (`call_shot`), or the ball to
strike from `state.cueable`. Test with `FPtMockLink::SetCallShotRequired`.

**C13 viewer.** In viewer mode bind `OnShowRequest` in `OnWorldBeginPlay`, build the scene
from each shot header (`Table`, `Balls`) with C3, play with C2 (parallel mode with one ball
group per shot), shot list with next and previous, title, camera; Esc answers `ack`.
`-PtMock -PtMode=viewer` makes the mock send all golden shots.

**C14 frame export.** In export mode bind `OnRenderFramesRequest`, build the scene, step
the player (`SetAutoAdvance(false)`, `Seek(i / fps)`), render offscreen at the requested
size, read back, `PtImageFrame::Encode` (gray as pooltool), answer in parts; frame count
`PtProtocol::ExpectedFrameCount`. `-PtMock -PtMode=export` makes the mock request pool_pot
at 230 x 144, 30 fps. Rendering tests `PoolToolGpu.Export.*` with `run_tests.ps1 -Gpu`.

### API changes of wave D (D1)

Added (nothing frozen was renamed): `UPtCueSubsystem::SetDrawBack(cm)` and
`APtCueActor::SetDrawBack(m)`; `UPtCallShotSubsystem::OnBackOut`;
`UPtMenuSubsystem::SetNotice` / `GetNotice`; `UPtUserSettings::CaromCloth`,
`GetCaromClothName`, `ApplyCaromLook` (C7's `EPtClothColour`, `ClothColour`, `ClothRgb`
and `ApplyClothColour` are gone: C3's styled table never read the geometry's cloth colour);
`UPtViewerSubsystem::ToggleParallel`, `Scrub`; `UPtGameFlowSubsystem::StartAutoplay`,
`IsAutoplaying`; `FPtMockLink::SimulateConnectionLoss` now fails the answers still queued
with `Disconnected`, as its header said. Trajectory flag bit 2 `ABSENT` (CONTRACT 4.1, 4.3):
a ball gone before the shot is hidden for the whole shot (`BallTrack::IsAbsent`).

### API changes of wave D (D2 to D4, D-merge)

New areas: `Perf/` (D2, the probe above), `Audio/` (D3: `UPtAudioSubsystem`,
`FPtAudioSchedule`, `PtAudio` settings). Nothing frozen was renamed; added:

- **C2 player (D3):** `UPtPlaybackSubsystem::OnStarted(const FPtShotData&)`, broadcast at the
  end of `Play` (not `PlayMany`) when the shot is loaded and time is 0.
- **C14 export (D2), `PtExportRenderer.cpp`:** the scene capture copies the settings of the
  level's `PtExposure` volume (exposure, bloom, vignette), turns eye adaptation on and keeps
  a view state (`bAlwaysPersistRenderingState`, which a manual exposure needs too); it logs
  `[Export] exposure from the level's PtExposure volume: yes`. Without the volume the
  exposure stays 1, and with D2's physical light every frame would be white.
- **C3 tables (D2):** `FPtSurfaceLook::Coat`, `CoatRoughness`, `WithCoat(...)` (clear coat
  for wood and paint); `PlaceRoom` hangs `PtLamp` over a model table too. **(D4):**
  `UPtTableSubsystem::GetShadowScene()`; `APtBallActor::GetContactShadow`,
  `IsContactShadowVisible`, `GetContactShadowStrength`, `GetContactShadowRadius`,
  `UpdateContactShadow` (the disc under each ball, `Private/Table/PtPocketShadow.*`);
  `APtTableActor::GetPocketMesh()` (baskets under the snooker model's middle pockets,
  `PtPocketBasket.*`).
- **C7 menus (D-merge):** the settings page's Audio part (above); `SPtSlider` (a 0..1 row:
  left and right step 5 percent, a click or drag on the bar sets it, the percentage written
  beside it); `UPtMenuSubsystem::ShouldSaveSettings()` (false with `SetSettingsForTest`, so the
  audio rows save only in the game). Reset to Defaults also resets the audio.

## 10. Known traps (found by B1; wave C and D added the later ones)

- No `EditorStartupMap` in `DefaultEngine.ini`: the editor dies at its first tick ("Null
  assigned to TNotNull") when that map does not exist, which it does not in a fresh worktree.
- The editor writes settings into `Config/` on first start when a plugin wants them (the
  AndroidFileServer plugin wrote a random token; it is disabled now). Check `git status`
  before committing and do not commit such changes.
- Zen (the shared DDC server) must see one data path on this machine: do not set
  `UE-LocalDataCachePath` / `UE-ZenDataPath` or start other Unreal projects meanwhile, or Zen
  restarts with another folder.
- Commit memory, not RAM, limits parallel clean builds: about 22 GB of the 36.7 GB commit
  limit are in use before any build; three clean builds in parallel reach about 35 GB. UBA
  delays compiler starts until memory is free, so builds slow down instead of failing.
- (C14) An uncooked game compiles a material's shaders on demand and draws the default
  material until then, and in `-game` a component gets no render proxy until PSO
  precaching has finished. A scene built and captured in the same frame needs
  `UMaterialInterface::EnsureIsComplete` and a wait for `IsPSOPrecaching()`, as
  `PtExportRenderer.cpp` does.
- (C9) Unreal calls a multicast delegate's listeners last bound first. A package that
  binds C8's `OnCancel` while it is active (C12) runs before C9, which bound at the start.
- (D1) The log redirector may hand early lines (the engine's echo of the command line)
  to an output device added later: a log watcher that looks for text from the command
  line must skip those lines (`PtScreenshotSubsystem.cpp` does).
- (D1) Interchange's glTF import builds Nanite meshes by default, and the imported
  materials lack Nanite's usage flag, so the game draws such a mesh with the default
  material ("missing usage flag Nanite"). The import scripts switch Nanite off in the
  pipeline (`build_nanite`). Editor subsystems such as `StaticMeshEditorSubsystem` do not
  exist in a commandlet, so settings must go through the import pipeline.
- (D1) A Python command line (`subprocess` with a list) quotes an argument with spaces as
  a whole; Unreal then reads `-Key=` values only up to the first space. Pass values
  without spaces from Python (`pt_unreal.screenshot_args` checks the wait text).
- (D1) A camera above `lights_height` looks onto the table's lamp mesh; C5 hides the lamp
  then. A top-down protocol camera in a test needs that, or its picture is the lamp.
- (D2) A scene capture has no eye adaptation: its exposure is 1 and it ignores the level's
  post process volume, so with physical light every captured frame is white. Copy the
  volume's settings and keep a view state (`PtExportRenderer.cpp`).
- (D2) Single-sided wall planes did not cull consistently from outside in this engine
  version (a plane and its flipped twin behaved differently); the room's walls are boxes.
- (D3) The editor's embedded Python has no numpy: an asset script that needs it runs a
  helper with the venv Python (`import_audio_sounds.py` finds it through `POOLTOOL_PYTHON`,
  the checkout's `.venv`, or the main checkout's from a worktree).
- (D3) Every tool passes `-NoSound`: the engine then creates no audio device, so headless
  tests and offscreen runs check the sound schedule, never what is heard.
- (D4) `PostInitializeComponents` is not called for actors in the automation tests' world:
  set things up from a call the tests make (D4's ball shadow sets up in `SetBall`).
- (D-merge) A Slate widget's enabled state is a cached attribute that Slate refreshes only
  when it paints: in a headless test `IsEnabled()` keeps its first value. Read the bound
  attribute directly where a test depends on it (`SPtSlider::IsActive`).
- (D-merge) A `-windowed` game larger than the desktop's work area is shrunk, even with
  `-RenderOffscreen`: 1920 x 1080 came out 888 x 500 here. `screenshot.ps1` and
  `pt_unreal.OFFSCREEN_ARGS` pass `-ForceRes`.
- (E4) The engine's WebSocket client (libwebsockets) sends `Origin: http://127.0.0.1`, as a
  browser page on that address would; ptserver refuses browser origins unless the
  handshake has `X-PtServer-Client` (`PtProtocol::ClientHeader`), which
  `FPtWebSocketTransport` sends. A new client in C++ must send it too.
- (E4) Two owners of the mouse cursor fight: C7's menu used to restore the cursor it saw
  when it opened, which could be older than `APtPlayerController`'s cached state, so a
  game after "back to the menu" opened in ball in hand with a hidden cursor. The
  controller owns cursor and input mode; others call `InvalidateCursor()`, and
  `ApplyCursor` also checks the cursor's actual visibility.
- (E4) `FPtWebSocketLink::Connect` on a failed or disconnected link no longer reports
  `Disconnected` before `Connecting`; a listener that gives up on `Disconnected` (C9) would
  otherwise abandon the game it just started.
- (E4) `place_cue_ball` and `call_shot` are answered with an ack and no state: whoever
  keeps a copy of the state applies the ack to it (C9 does for both since wave E).
