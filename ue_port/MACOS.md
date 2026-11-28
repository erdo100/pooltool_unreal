# Playing the Unreal version on macOS

**Status: not available yet.** The published build
([`ue-playtest-2026-11-28`](https://github.com/erdo100/pooltool_unreal/releases/tag/ue-playtest-2026-11-28))
runs on Windows only. This page says why, what you can try on a Mac today, and what a macOS
build needs. **Nothing on this page has been tried on a Mac yet**: it comes from reading the code
and the tools, and a Mac owner who tries it will find more. Reports are welcome as issues.

## Why the Windows build does not start on a Mac

- `PoolToolUE.exe` is a Windows program that draws with Direct3D 12. On a Mac, Unreal Engine
  draws with Metal, so the game has to be built for macOS, and Unreal builds for macOS only
  on a Mac with Xcode.
- The physics server runs on a Python that is bundled with the game (`PtRuntime\`). The bundled
  one is a Windows Python with `.exe` and `.dll` files.

The Unreal project itself is not tied to Windows: it names no target platform, and the Python
server (pooltool and `ptserver`) runs on macOS. What is tied to Windows is listed below.

## What you can try on a Mac today

| Way | What to expect |
|---|---|
| The original pooltool interface (Panda3D) | Runs natively on macOS: `pip install pooltool-billiards`, see [pooltool's install guide](https://pooltool.readthedocs.io/en/latest/getting_started/install.html). Same physics and rules, pooltool's own look and controls, not this Unreal front end. |
| The Windows build in CrossOver (Apple silicon) | CrossOver translates Direct3D 12 to Metal, and some Unreal Engine 5 games run with it while others crash. This game also starts a Windows Python that compiles code at run time (numba). Untested: it may or may not work. CrossOver is paid software with a trial. |
| The Windows build in a virtual machine (Parallels) | Unclear: sources disagree on whether Parallels supports Direct3D 12. Not recommended. |

## What a macOS build needs

There are two levels. **A** is enough to play on the Mac that built it; **B** gives an app you
can hand to other Mac users.

### Hardware and software

| What | Notes |
|---|---|
| A Mac with Apple silicon (M1 or newer) | Intel Macs are not considered here. |
| Xcode | Free from the App Store; use the version that Epic's release notes require for Unreal Engine 5.8. |
| Unreal Engine 5.8 for macOS | From the Epic Games Launcher (free, needs an Epic account). By default it goes to `/Users/Shared/Epic Games/UE_5.8`. |
| Python 3.13 | For the server and the asset scripts, as on Windows. |
| Disk | Engine, build and shader cache take tens of GB. |

### Changes in this repository

These can be prepared on Windows but only tested on a Mac.

| Where | Today | Needed for macOS |
|---|---|---|
| `ue/PoolToolUE/Source/PoolToolUE/Private/Packaging/PtRuntimePaths.cpp` | Looks for `python/python.exe` in the bundle and `.venv/Scripts/python.exe` in a checkout. | `python/bin/python3` and `.venv/bin/python` on macOS. Until then, `-PtPython=<path>` overrides it (level A works without this change). |
| `ue/PoolToolUE/Source/PoolToolUE/Private/Link/PtServerProcess.cpp` | On Windows a job object ends the server even when the game crashes. Other platforms already start the server through the engine's `FPlatformProcess::CreateProc`. | The server is started with `--once` and stops when the game's connection closes, which also covers a crash. A watch on the parent process would be the macOS counterpart of the job object. |
| `ue/packaging/make_runtime.py` | Bundles the Windows Python of the venv (`python.exe`, `DLLs\`, a `._pth` file). | A macOS variant: a relocatable Python (for example a python-build-standalone build) with the same packages, placed where the app looks for it. |
| `ue/tools/*.ps1`, `ue/tools/pt_unreal.py` | PowerShell with Windows paths (`Build.bat`, `Win64`, `UnrealEditor-Cmd.exe`, `robocopy`). | Shell scripts or `pwsh` with the macOS paths (`Engine/Build/BatchFiles/Mac/Build.sh`, `Engine/Build/BatchFiles/RunUAT.sh`, `Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor`). `pt.show(..., backend="unreal")` goes through `pt_unreal.py`. |
| `ue/PoolToolUE/Scripts/import_audio_sounds.py` | Starts `.venv\Scripts\python.exe` to synthesise the sounds. | Set `POOLTOOL_PYTHON` to the venv's Python (it is read first), or add the macOS path. |
| `ue/PoolToolUE/Config/DefaultEngine.ini` | Direct3D 12 for Windows; Lumen's async compute off (a guard against a GPU hang seen on Windows). | Nothing required to start; the Metal settings and the look need checking on the Mac. |

### A: play from a checkout on the Mac

1. Clone and set up Python:

   ```bash
   git clone https://github.com/erdo100/pooltool_unreal.git
   cd pooltool_unreal
   python3.13 -m venv .venv
   .venv/bin/python -m pip install --upgrade pip
   .venv/bin/python -m pip install -e .
   .venv/bin/python -m pip install -r ptserver/requirements.txt
   ```

   On macOS pooltool takes Panda3D from PyPI, so no extra index is needed.

2. Build the editor target:

   ```bash
   "/Users/Shared/Epic Games/UE_5.8/Engine/Build/BatchFiles/Mac/Build.sh" \
       PoolToolUEEditor Mac Development -Project="$PWD/ue/PoolToolUE/PoolToolUE.uproject"
   ```

3. Generate the assets. `Content/` is not in git; the editor Python scripts make it. Run every
   `ue/PoolToolUE/Scripts/import_*.py` in name order, then every `build_*.py`, each in its own
   headless editor, as `ue/tools/rebuild_assets.ps1` does on Windows: normally with
   `-run=pythonscript -script="<script>" -unattended -nopause -nullrhi`; a script whose first ten
   lines say `# pt-mode: editor` with `-ExecutePythonScript="<script>"` instead; one that says
   `# pt-gpu` without `-nullrhi`. Set `POOLTOOL_PYTHON=$PWD/.venv/bin/python` first.

4. Start the game, uncooked, with the venv's Python:

   ```bash
   "/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" \
       "$PWD/ue/PoolToolUE/PoolToolUE.uproject" -game -windowed -ResX=1600 -ResY=900 \
       -PtPython="$PWD/.venv/bin/python"
   ```

   The first start compiles shaders and pooltool's numba cache, so it takes minutes.

5. Check every game type with the autoplay (`-PtAutoplay=4 -PtGameType=NINEBALL` and so on,
   see `BUILD.md`) and look at the picture: light, shadows and materials may differ on Metal.

### B: a packaged app for other Mac users

1. The changes in the table above, at least `PtRuntimePaths.cpp` and a macOS `make_runtime.py`.
2. Package with `RunUAT.sh BuildCookRun -platform=Mac` (the Windows options are in
   `ue/tools/package.ps1`), put the bundled Python where the app looks for it (inside the `.app`,
   where `FPaths::RootDir()` points), and check the app from a copy, as on Windows.
3. Hand it on. macOS blocks the first start of an app that is not notarised by Apple. The person
   who downloads it allows it once in System Settings → Privacy & Security → "Open Anyway", or
   removes the download flag in Terminal with `xattr -dr com.apple.quarantine <folder>`. Without
   that step it takes signing and notarisation, which need a paid Apple Developer Program
   membership.

If you have a Mac and want to try level A, please open an issue with what happened.
