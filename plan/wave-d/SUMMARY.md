# Wave D: summary

Wave D merged and wired the fourteen wave C packages (D1), then polished the look (D2),
added sounds (D3) and made pocket drops and balls in the air read on screen (D4); a last
integrator merged D2 to D4. Written by the main session from the integrator's result,
because the harness does not let subagents write report files. Saturday 28 November 2026,
mains power, UE 5.8, RTX 4070 Laptop GPU, venv pooltool 0.6.0.

Per package: `plan/wave-d/D1.md` to `D4.md`. Interfaces and traps: `ue_port/WAVE_C.md`.

## What wave D delivered

- **D1, merge and wire** (`03a685c0`): all fourteen branches merged with `--no-ff` and no
  conflict; the wave C needs applied (screenshot wait fix, ABSENT trajectory flag, C9 wiring
  of C7, C8, C11 and C12, carom style and cloth applied before `SpawnTable`, mock fixes,
  cue without Nanite). Added `-PtAutoplay=<n>`, `ue/tools/viewer_check.py`,
  `ue/tools/export_check.py` and a packaged smoke test that plays two shots with the
  bundled Python.
- **D2, look** (`295e8516`): the level lit in physical units: the table lamp (9000 lm) as
  the main light, a soft side fill, a dim room with walls and ceiling, manual exposure
  EV100 8.3. Cloth with sheen and weave; wood and paint with a clear coat; clear coat on
  balls and cue. The frame export copies the level's exposure. A frame-time probe
  `-PtPerf`.
- **D3, sounds** (`c07fc177`): seven sounds synthesised with numpy at build time (cue
  strike, ball-ball, cushion, pocket drop, pocket bottom, cloth landing, rolling loop),
  scheduled from the shot's events and played in step with the playback time (pause,
  speed, seek, rewind). Master volume and on/off in the settings page.
- **D4, pocket drops** (`fc641058`): a contact shadow under every ball, baskets under the
  snooker middle pockets, a `-PtDemo=Pocket` scene, and the Pocket tests: 0 of 21,924
  golden trajectory samples pass through the cloth, a rail or the floor.
- **Integrator**: the three merges, the Audio part of the settings page, `-ForceRes` for
  offscreen runs, the pocket demo's extra light made optional, `WAVE_C.md` and
  `CONTRACT.md` updated (`6409c7ee`, `9fd73043`, `17a5ab0f`).

## Tests (PowerShell, checkout root, `PYTHONNOUSERSITE=1`)

| Command | Result |
|---|---|
| `ue\tools\rebuild_assets.ps1` | 8 scripts, 71 s, 0 Python errors |
| `ue\tools\run_tests.ps1 -Python venv` | 114 tests: 112 passed, 2 with their known warnings (Cue.Strike, Viewer.BadShow), 0 failed |
| `ue\tools\run_tests.ps1 -Gpu -NoBuild` | 4 of 4 passed |
| `.venv\Scripts\python.exe -m pytest -q tests/ptserver` (D1) | 192 passed, 1 skipped |
| `ue\PoolToolCore\build_tests.cmd` (D1) | 52 passed |

## End to end with the real server

One autoplayed game per game type from the main menu, 4 strokes each, no LogPoolTool
warning or error in any log:

| Game | Result | Time |
|---|---|---|
| Eight-ball | break with 1,178 events, 1 foul, 2 ball in hand, 3 calls, 1 ball potted | 37 s |
| Nine-ball | 3 fouls, 3 ball in hand (the first launch crashed in its first frame, see below) | 38 s |
| Three-cushion | 0 fouls | 39 s |
| Snooker | 1 foul (ball not on), score 0 : 6 | 42 s |
| Sum to three | score 0 : 1 | 40 s |

- `viewer_check.py --res 1920x1080`: ok, `pt.show(..., backend="unreal")` returned after
  16.1 s per show.
- `export_check.py`: ok in every format, 140 frames at 480 x 300; zip, dir, hdf5 and gzip
  bit-equal to npy.
- Every shot logged its audio schedule (20 of 20). Nothing was heard: all runs use
  `-NoSound`.

## Frame time at a real 1920 x 1080

| Scene | Epic | High |
|---|---|---|
| Carom table demo, corner view | 62 to 65 fps, GPU 14.8 to 15.5 ms | 139 to 140 fps, GPU 6.8 ms |
| Nine-ball game from the break, real server | 67 to 71 fps, GPU 13.6 to 14.4 ms | 122 to 142 fps, GPU 6.6 to 7.7 ms |

The targets (60 fps at Epic, 120 at High) are met, GPU-bound, with little margin. D2's own
numbers (169 to 196 fps) were taken at 888 x 500: Unreal shrinks a windowed game larger
than the desktop's work area even offscreen. `-ForceRes` fixes that for the tools.

## First-frame GPU crash

3 of the first 17 game launches after `rebuild_assets.ps1` crashed in frame 0 or 1
(`DXGI_ERROR_DEVICE_HUNG`, DRED page fault), each time with Lumen's
`UpdateWorldRadianceCaches` on the async compute queue; 0 of the next 70 launches crashed.
An experiment of 40 launches with and without `r.Lumen.AsyncCompute=0` had no crash in
either variant, because the cold state after a shader change could not be recreated. The
workaround is unproven and not applied.

## Open points for wave E

- The first-frame GPU crash: reproduce it after a material change, test
  `r.Lumen.AsyncCompute=0`, and check whether the packaged game shows it at all.
- Frame rate at 1080p Epic has little margin: Lumen quality, the fill light's soft shadow,
  TSR screen percentage.
- Sounds never heard. A break schedules 532 sounds within tenths of a second: consider a
  minimum relative speed for ball-ball, merging cues a few ms apart, and a concurrency
  limit.
- A pocketed or off-table ball is hidden after its last sample (CONTRACT 4.3 unchanged).
  Keeping it visible needs a rest depth per table model and a new flag.
- Model table cloths come from the models' textures (pool teal, snooker lime).
- From D1: no HUD in exported frames; parallel mode does not dim inactive shots; "Table
  off" hides the whole table; no camera-slot overlay; several movable balls end the turn
  at each placement; no undo; never driven by a person with mouse and keyboard in a
  visible window.
- From D3: off-table bounces are silent; cushion volume uses the full ball speed.
- From D4: the contact shadow is a flat disc that ignores the lamp's position.
