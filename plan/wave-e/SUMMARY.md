# Wave E: summary

Wave E reviewed the whole port (E1 to E3), ran the packaged game end to end from a copy
outside the repository (E5), fixed what the reviews found (E4), ran the final tests (E6) and
wrote the build and playtest documents (E7). Written by the main session from the agents'
results and its own checks, because the harness does not let subagents write report files.
Saturday 28 November 2026, 15:20 to 18:10, mains power, UE 5.8, RTX 4070 Laptop GPU, venv
pooltool 0.6.0. Agent tokens: 2.50 M.

Interfaces and traps: `ue_port/WAVE_C.md`. For people: `ue_port/README.md`,
`ue_port/BUILD.md`, `ue_port/PLAYTEST.md`.

## What wave E delivered

- **E1, C++ review:** most of the code holds up (bounds-checked binary frames, a server
  process in a kill-on-close job, weak references and generation counters on every link
  callback). Four defects in how the packages work together, all fixed by E4:
  - the cue ball jumped back after a ball-in-hand placement when a replay ran or g was
    released, so the player aimed from a spot the server did not use;
  - the menu and the player controller both managed the cursor, so a game started from the
    menu after game over could open in ball in hand with no pointer;
  - starting a game while the link was Failed abandoned the game it had just started;
  - releasing c while a call was in flight dropped the server's answer.
- **E2, protocol and Python review:** the message set, binary frames, frame count and axis
  conversion match on both sides. Two important defects, fixed by E4 (`2b0dffae`):
  - any web page in the user's browser could connect to the localhost server. Handshakes
    with a browser Origin now get 403 unless they carry a client header a page cannot set;
    Unreal sends it;
  - the packaged server shared `~/.config/pooltool` with other pooltool installs. It now
    uses `%LOCALAPPDATA%\pooltool_unreal\pooltool_config`.
- **E3, test gaps:** the same placement bug, an autoplay that reported success after a
  failure, real-server tests that were skipped silently, missing assets that no check saw,
  and untested wave D keys. All closed by E4 except two partial items (see open points).
- **E5, packaged game from a copy** (`5131383e`): all five game types played 4 strokes with
  the bundled Python, `pt.show` and the frame export passed against the packaged exe, 0
  crashes in 15 launches in a row. Found the cold first start: about 90 s until the server
  is ready at a new place, 7 s from the second start.
- **E4, fixes** (`2b0dffae` to `bf22cfb4`, 8 commits): 28 findings, all real; every
  important one fixed with a test. Also:
  - sounds thinned: impacts below 0.1 m/s silent, cues of one kind within 10 ms merged, at
    most 6 clicks per 50 ms. A break now schedules 14 sounds instead of 216;
  - `r.Lumen.AsyncCompute=0` as a guard against the first-frame GPU hang (not reproduced in
    18 launches after material changes, so not a proven fix);
  - two Epic scalability values set to the engine's High values. Alternated A/B on the
    nine-ball view: 50 to 52 fps before, 56 to 57 fps after;
  - `run_tests.ps1` uses the venv by default and fails on skipped tests; new
    `ue/tools/autoplay_check.py`; the package smoke test renders from the main menu and fails
    on warnings and DXGI errors.
- **E6, final test run:** everything green except five ruff style findings, which the main
  session cleared afterwards (`d7817414`, no change in behaviour; the synthesised sounds are
  byte-equal).
- **E7, documents** (`aa1edbec`): `ue_port/README.md`, `BUILD.md` (fresh clone to packaged
  game) and `PLAYTEST.md` (start, keys per mode, settings, what feedback helps).

## Tests

E6, HEAD `aa1edbec` (PowerShell, checkout root, `PYTHONNOUSERSITE=1`):

| Command | Result |
|---|---|
| `python -m pytest -q` (whole repository) | 2552 passed, 1 skipped (the cold-compile measurement) |
| `ue\PoolToolCore\build_tests.cmd` | 52 passed |
| `ue\tools\rebuild_assets.ps1 -Clean` | 8 scripts, 0 Python errors |
| `ue\tools\run_tests.ps1 -Python venv` | 123 tests: 121 passed, 2 with their known warnings, 0 failed, 0 skipped |
| `ue\tools\run_tests.ps1 -Gpu` | 4 of 4 passed |
| `ue\tools\autoplay_check.py --shots 4` (editor build) | ok, all five types |
| `ue\tools\package.ps1 -Clean` | exit 0, 1,421 MB, smoke test from the main menu passed |
| `autoplay_check.py --exe <copy>` | ok for all five types once the numba cache was warm |
| `viewer_check.py --exe <copy>`, `export_check.py --exe <copy>` | ok |

Main session, HEAD `d7817414`:

| Command | Result |
|---|---|
| `.venv\Scripts\ruff.exe check ptserver ue/tools ue/packaging ue/PoolToolUE/Scripts` | all checks passed |
| `ue\tools\run_tests.ps1` | 123 tests: 121 passed, 2 with warnings (Cue.Strike: strike without a posed stroke; Viewer.BadShow: show without shots; both test error paths), 0 failed, 0 skipped |
| `.venv\Scripts\python.exe -m pytest -q tests/ptserver tests/test_no_panda3d_import.py` | 215 passed, 1 skipped |
| Packaged `PoolToolUE.exe -windowed -ResX=1600 -ResY=900`, visible window | main menu reached, server ready 10.9 s after the start, no LogPoolTool warning or error, clean exit with the server |
| Diff `ec4a6d10..d7817414` searched for user paths, mail addresses and table makers' names | none |

## Frame time at a real 1920 x 1080

| Run | Epic | High |
|---|---|---|
| Wave D, carom table demo | 62 to 65 fps, GPU 14.8 to 15.5 ms | 139 to 140 fps, GPU 6.8 ms |
| E6, carom table demo, after 40 min of GPU load | 57 to 58 fps, GPU 16.8 to 17.0 ms | 72 to 96 fps, GPU 7.1 to 7.3 ms |
| Main session 18:06, carom table demo, after 13 min idle | 58 fps, GPU 16.7 ms | 115 fps, GPU 8.1 ms |

Absolute numbers on this laptop drift by 2 ms of GPU time and more with temperature and with
whatever else runs (E4 saw the same scene's baseline move from 17.4 to 15.1 ms in one
session). Only alternated runs compare two settings fairly, and E4's alternated run showed
the new settings faster. Epic is at or just under the 60 fps target; High is just under 120.

## Start-up

- In place (`ue\PoolToolUE\Packaged\Windows`, numba cache warmed by `package.ps1`): server
  ready after about 11 s.
- At a new place: about 90 s until the server is ready, because pooltool's numba cache is
  keyed by the location. `PtRuntime\tools\warm_numba_cache.cmd` run once at the new place
  fixes it; the connecting message now says the first start takes a minute or two.
- No first-frame GPU crash in about 45 launches during wave E.
- The package is a Development build (logs on, window title says so).

## Open points for wave F (after the playtest)

- **The playtest itself:** aim and stroke feel, cameras, look, ball in hand and call shot,
  sounds heard for the first time, frame rate.
- **Frame rate:** the largest cheap option left is TSR at 83 % screen percentage (+29 % fps
  at Epic, softer picture); a graphics setting for it is the user's decision.
- **A per-start secret** for the server: web pages are kept out, other local processes are
  not.
- **Partial items:** negative tests for refused placements and balls that may not be struck
  (E3.8); a save-and-load test for the user settings (E3.12).
- **From wave D, unchanged:** no HUD in exported frames; parallel viewer mode does not dim
  inactive shots; no camera-slot overlay; no undo; a pocketed ball disappears after its last
  sample; model cloth colours fixed for pool and snooker; flat contact shadow.
- **Snooker look:** E5 found the snooker frame very dark from the corner camera; a look
  question for the playtest.
- **autoplay_check.py** counts a nine-ball game that ends early by a legal 9 as a failure; it
  should accept a game over before the shot count.
