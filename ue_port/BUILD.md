# Building and running

From a fresh clone to a running game and a packaged game on Windows (for macOS, which is not
supported yet, see [`MACOS.md`](MACOS.md)). Paths are written as
placeholders: `<repo>` is your clone, `<UE_ROOT>` the folder that holds `Engine\` (Unreal Engine
5.8, by default `C:\Program Files\Epic Games\UE_5.8`). Commands are PowerShell, run from
`<repo>` unless said otherwise.

## 1. Prerequisites

| What | Notes |
|---|---|
| Windows 11, 64 bit | The tools are PowerShell scripts (Windows PowerShell 5.1 is enough). |
| A GPU with Direct3D 12 | Everything that renders needs it, offscreen runs too. Developed on a laptop RTX 4070. |
| Git | |
| Visual Studio 2026 (Community is enough) | Workload "Game development with C++", with the MSVC toolset 14.50 (v145) and a Windows 10 or 11 SDK (10.0.26100 was used). Unreal Engine 5.8 must accept the toolset you install: the project was built with MSVC 14.50.35717. If UnrealBuildTool complains about the toolchain, install the toolset it names. |
| Unreal Engine 5.8 | From the Epic Games Launcher. 5.8.4 was used. Registered in the registry, which is how the tools find it; set `POOLTOOL_UE_ENGINE` to `<UE_ROOT>` if yours is elsewhere or not registered. |
| Python 3.13, 64 bit | From python.org. The packaged game bundles the base Python of the venv you build with, so use 3.13 for the venv. pooltool itself allows 3.10 to 3.13. |
| Disk and memory | The packaged game is about 1.4 GB and its Python runtime about 400 MB. Clean builds are limited by commit memory (RAM plus page file) more than by RAM: three clean builds at once reached 35 GB of a 36.7 GB limit on the development machine. The tools queue builds, so this slows a run down instead of failing it. |

## 2. Clone and Python environment

```powershell
git clone <url of this repository> <repo>
cd <repo>
git checkout unreal

py -3.13 -m venv .venv
.venv\Scripts\python.exe -m pip install --upgrade pip
.venv\Scripts\python.exe -m pip install -e . --extra-index-url https://archive.panda3d.org/simple/
.venv\Scripts\python.exe -m pip install -r ptserver\requirements.txt
.venv\Scripts\python.exe -m pip install pytest
```

pooltool pins Panda3D to a development build (`panda3d==1.11.0.dev4085+shaderpipeline.388`)
that is not on PyPI, hence `--extra-index-url`. The server never imports Panda3D; it is installed
only because pooltool depends on it, and the packaged runtime leaves it out. Do not run `uv sync`
on top of this venv: it would remove `websockets`, which `uv.lock` does not know.

The tools expect the venv at `<repo>\.venv`. Run every Python tool of the repository with
`PYTHONNOUSERSITE=1` set (`$env:PYTHONNOUSERSITE = "1"`) so packages from your user site cannot leak in.

### Settings folder (`POOLTOOL_CONFIG_DIR`)

pooltool keeps its settings in `~/.config/pooltool` and moves aside a `resolver.yaml` that it
does not recognise. To keep this checkout apart from any other pooltool on the machine:

- The server (`python -m ptserver`) does it itself. Unless `POOLTOOL_CONFIG_DIR` is set, it uses
  `%LOCALAPPDATA%\pooltool_unreal\pooltool_config`.
- Your own scripts (`pt.show`, frame export, pytest) run pooltool in their own process and
  would use `~/.config/pooltool`. Set the variable for them, for example
  `$env:POOLTOOL_CONFIG_DIR = "<repo>\.pooltool_config"` (that folder is ignored by git), or put
  the same two lines in a `sitecustomize.py` in the venv's `site-packages`.

## 3. Build the game

```powershell
ue\tools\build.ps1            # editor target, Development
ue\tools\rebuild_assets.ps1   # every generated asset: Content\ is not in git
```

- Use only these tools. Never call `Build.bat`, `RunUBT.bat` or the editor for a build:
  `Build.bat` holds one machine-wide lock for the whole build, and `build.ps1` starts
  UnrealBuildTool with the flags that avoid it (`-NoMutex -NoUBA -UBADisableRemote`). The tools
  take their own locks (`ue-build`, `gpu`; `WAVE_C.md` section 3), so two tool runs never collide.
- A clean build takes about two to five minutes, an edited `.cpp` seconds. `-Clean` rebuilds from
  scratch; `-Target Game` also builds `PoolToolUE.exe` (the package script does it for you).
- `rebuild_assets.ps1` runs every `Scripts\import_*.py`, then every `Scripts\build_*.py`, each in a
  headless editor (about 70 seconds). Run it once after cloning and again after every merge or
  change in `Scripts\`. Run all of it, not one script: `build_level.py` needs materials the
  import scripts make. It needs no GPU. `import_audio_sounds.py` starts the venv's Python to
  synthesise the sounds with numpy, so the venv must exist first.
- The first render of an uncooked project compiles shaders. `ue\tools\prefill_ddc.ps1` fills the
  shared shader cache once with an offscreen editor, so the first real start is quicker.
- Never open the editor window while a build of the same checkout runs (Live Coding blocks the
  build); the tools pass `-NoLiveCoding`.

## 4. Tests

```powershell
ue\tools\run_tests.ps1                 # all PoolToolUE.* automation tests, headless, with the real server
ue\tools\run_tests.ps1 -Gpu            # the rendering tests (PoolToolGpu.*)
ue\tools\run_tests.ps1 -Filter PoolToolUE.Playback
.venv\Scripts\python.exe -m pytest -q tests/ptserver
ue\PoolToolCore\build_tests.cmd        # the engine-independent C++ (MSVC 14.50, no Unreal)
```

- `run_tests.ps1` builds first, uses `.venv` for the server tests by default and **fails on a
  skipped test**. A checkout without `.venv` needs `-NoPython -AllowSkip`; a test that wants the
  built assets fails without `Content\` only when you pass `-RequireContent`. Exit codes: 0 pass,
  1 fail, 2 crash or no tests, 3 lock or build failed.
- `build_tests.cmd` looks for Visual Studio at
  `C:\Program Files\Microsoft Visual Studio\18\Community`; set `PTCORE_VCVARS` to your
  `vcvars64.bat` if it is elsewhere.
- End-to-end checks with the real server and a rendering Unreal, all offscreen:

```powershell
$env:PYTHONNOUSERSITE = "1"
.venv\Scripts\python.exe ue\tools\autoplay_check.py        # one played game per game type
.venv\Scripts\python.exe ue\tools\viewer_check.py          # pt.show with backend="unreal"
.venv\Scripts\python.exe ue\tools\export_check.py          # frame export in every format
ue\tools\screenshot.ps1 -Out shot.png -GameArgs '-PtMock -PtDemo=Table'   # one picture, no window
```

`WAVE_C.md` section 1 lists every tool with its options.

## 5. Run the game from the checkout

The game starts its server itself. In a checkout it uses `<repo>\.venv\Scripts\python.exe`, or the
interpreter you name with `-PtPython`:

```powershell
& "<UE_ROOT>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "<repo>\ue\PoolToolUE\PoolToolUE.uproject" `
    -game -windowed -ResX=1600 -ResY=900 -NoLiveCoding `
    -PtPython="<repo>\.venv\Scripts\python.exe"
```

This is the uncooked game, the same way the tools start it. It needs the built editor target and
the rebuilt assets, and the first start compiles shaders and, in a new place, pooltool's numba
cache (a minute or two; the game says "Connecting to the server"). It takes no tool locks, so do
not start it while a build or a test run is going. The main menu opens; see `PLAYTEST.md`.

Useful arguments: `-PtMock` (no server, a fake one with canned data), `-PtDemo=<Area>` (a demo
scene, `WAVE_C.md` section 7), `-PtDemo=Game -PtGameType=NINEBALL` (a game at once, without
the menu), `-PtAutoplay=<n>` (the game plays n strokes by itself), `-PtServer=ws://127.0.0.1:<port>`
(connect to a server you started with `python -m ptserver`, which is easier to debug). The log is
`ue\PoolToolUE\Saved\Logs\`, the server's log `ptserver.log` in the same folder.

## 6. `pt.show` with the Unreal backend

```python
import pooltool as pt

system = pt.System.example()
pt.simulate(system, inplace=True)
pt.show(
    system,
    backend="unreal",
    executable=r"<UE_ROOT>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe",
    project=r"<repo>\ue\PoolToolUE\PoolToolUE.uproject",
    extra_args=["-windowed", "-ResX=1600", "-ResY=900"],
)
```

Run it with the venv's Python from `<repo>` (so that `ptserver` can be imported) and with
`POOLTOOL_CONFIG_DIR` set. The call blocks until you press Esc in the window. A list or a
`MultiSystem` shows the shots one after the other (n and p, Enter for parallel mode).

Instead of arguments you can set `POOLTOOL_FRONTEND=unreal` (makes `backend="unreal"` the default),
`POOLTOOL_UNREAL_EXE` (a packaged `PoolToolUE.exe`, which needs no `project`, or the editor
executable above) and `POOLTOOL_UNREAL_PROJECT` (the `.uproject` for an editor executable). The
first call starts Unreal, later calls reuse it. Without `executable` and `POOLTOOL_UNREAL_EXE`
the call raises `FileNotFoundError`. `ue\tools\viewer_check.py --interactive` does the same with a
window for you.

## 7. Frame export

```python
from ptserver.frames import export_frames, render

UNREAL = dict(
    executable=r"<UE_ROOT>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe",
    project=r"<repo>\ue\PoolToolUE\PoolToolUE.uproject",
)

stack = render(system, size=(480, 300), fps=30, **UNREAL)
export_frames(system, "shot.zip", "zip", size=(480, 300), fps=30, **UNREAL)
```

`render` returns the frames as a `(frames, height, width, 3)` uint8 array (a gray argument drops
the last axis); `export_frames` writes them as `zip`, `dir`, `hdf5`, `npy`, `gzip` or `gif`. Unreal
runs offscreen with no window and no sound, and quits when the export ends. The system must be
simulated. `POOLTOOL_UNREAL_EXE` and `POOLTOOL_UNREAL_PROJECT` work here too.

## 8. Package the game

```powershell
ue\tools\package.ps1                 # assets, Python runtime, build, cook, stage, checks, smoke test
ue\tools\package.ps1 -SkipAssets     # when the assets are fresh (about 3.5 minutes)
```

Output: `ue\PoolToolUE\Packaged\Windows\PoolToolUE.exe` with `PtRuntime\` next to it (ignored by
git, about 1.4 GB). The steps are: `rebuild_assets.ps1`, `ue\packaging\make_runtime.py` (copies the
base Python of the venv and the packages the server needs, with no download and no pip, and
leaves Panda3D out), the editor and game targets, BuildCookRun, the runtime copy, a check that the
bundled Python serves every game type, the numba warm-up and a smoke test (the packaged game
renders offscreen from the main menu, plays two shots, and fails on an empty picture, a
LogPoolTool warning or error, or a `DXGI_ERROR`).

The Python for the runtime is `-Python`, else `POOLTOOL_UE_PYTHON`, else `<repo>\.venv`. It must
have pooltool's dependencies and `websockets`. More options: `-SmokeOnly` (only the checks on
what is packaged), `-Configuration Shipping`, `-NoSmoke`.

A wider check, from a copy outside the repository so that nothing depends on the checkout:

```powershell
python ue\packaging\check_packaged.py            # a game per game type, cold and warm start, repeated launches
.venv\Scripts\python.exe ue\packaging\run_tool_checks.py --exe <repo>\ue\PoolToolUE\Packaged\Windows\PoolToolUE.exe
```

The packaged folder can be copied anywhere. Where the game writes things: the server's
log, the saved sessions and pooltool's settings go to `%LOCALAPPDATA%\pooltool_unreal\`
(`logs\ptserver.log`, `sessions\`, `pooltool_config\`), the numba cache to `%LOCALAPPDATA%\pt\nc`
(a short path on purpose), and the game's own log and settings under `PoolToolUE\Saved\` next to
the exe. An installer can fill the numba cache at install time with `PtRuntime\warm_numba_cache.cmd`;
otherwise the first game start does, and takes a minute or two.

To publish a build, zip the `Windows` folder without `PoolToolUE\Saved\` (the game's log and
settings, player names included) and without `PoolToolUE.pdb` (debug symbols, about 370 MB, with
the build machine's paths), unpack the zip in a fresh place, run `check_packaged.py --stage` on the
unpacked folder, and attach the zip to a GitHub pre-release:

```powershell
robocopy ue\PoolToolUE\Packaged\Windows ue\PoolToolUE\Packaged\release\PoolToolUE-<name> /E /XD ue\PoolToolUE\Packaged\Windows\PoolToolUE\Saved /XF PoolToolUE.pdb
tar.exe -a -c -f ue\PoolToolUE\Packaged\release\PoolToolUE-<name>-win64.zip -C ue\PoolToolUE\Packaged\release PoolToolUE-<name>
```

The package carries `README.txt` (from `ue\packaging\README_PACKAGE.txt`) and `LICENSE.txt` next to
the exe, and the bundled Python keeps its own and every package's licence files. The deepest file
is 125 characters below the folder, so the README asks for a short path to unpack to (Windows stops
at 260 characters unless long paths are switched on).

## 9. Traps a builder hits

From `WAVE_C.md` section 10 and the work since; each cost somebody time.

- **No `EditorStartupMap` in `DefaultEngine.ini`.** The editor dies at its first tick if that map
  is missing, which it is in a fresh clone. Do not add one.
- **The editor rewrites `Config\` files on first start** when a plugin wants settings. Run
  `git status` before committing and commit none of that. Never commit `Content\`, `Saved\`,
  `Binaries\`, `Intermediate\` or `Packaged\`.
- **One shader cache.** The shared cache (Zen) must see one data path on the machine. Do not set
  `UE-LocalDataCachePath` or `UE-ZenDataPath` and do not start other Unreal projects with other
  cache settings meanwhile, or Zen restarts with another folder.
- **Run the tools, not the engine's batch files**, for the reasons in section 3. Give long
  commands a long timeout: a build, a test run, a screenshot or a package can take minutes.
- **Offscreen is still windowed.** A game larger than the desktop's work area is shrunk even with
  `-RenderOffscreen` (1920 x 1080 came out 888 x 500). The tools pass `-ForceRes`; pass it too
  when you start a game by hand for a measurement.
- **Arguments with spaces.** Unreal reads `-Key=value` only up to the first space. Pass values
  without spaces from Python and PowerShell (or quote the whole argument).
- **A scene built and captured in one frame is wrong** in an uncooked game: materials draw as the
  default material until their shaders compile, and a component gets no render proxy until PSO
  precaching ends. `PtExportRenderer.cpp` waits for both.
- **Exposure.** The level is lit in physical units with a fixed exposure. A scene capture ignores
  the level's post process volume, so every captured frame would be white; the export copies the
  volume's settings.
- **glTF import.** Interchange builds Nanite meshes by default and the imported materials then
  draw as the default material. The import scripts switch Nanite off in the import pipeline.
- **Numpy in the editor.** The editor's embedded Python has no numpy; an asset script that needs
  it runs a helper with the venv's Python.
- **Long paths and numba.** The numba cache folder must be at most 99 characters on Windows
  without long paths, or every simulation fails. The game picks `%LOCALAPPDATA%\pt\nc` and falls
  back to a shorter folder.
- **Clients must say who they are.** The server refuses connections that look like a web page
  (an `Origin` header with a scheme) unless they send `X-PtServer-Client`. Unreal's client does;
  a new client in C++ must too.
- **Mouse cursor.** The player controller owns cursor and input mode. Other code calls
  `InvalidateCursor()` and never sets the cursor itself.
- **Pipes.** A parent process must read the server's stderr or start it with `--log-file`;
  otherwise it stops answering once the pipe is full.
- **Locks.** A crashed tool leaves its lock slot; it is reclaimed when the holder process is gone.
  `ue\tools\lock.ps1 status` shows the slots, `lock.ps1 clean` removes stale ones.
- **A git worktree that links to a `.venv`** (a junction) must lose the link with `rmdir` before
  the worktree is removed; `rm -r` or `git worktree remove` would follow it into the venv.
