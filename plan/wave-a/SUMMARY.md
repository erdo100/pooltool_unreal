# Wave A: summary

Wave A of `plan/unreal_port_plan.html` (Python and preparation) ran on 2026-11-28 as one workflow with ten
agents: A0 wrote the contract and a working skeleton on `unreal`, A1 to A8 worked in their own worktrees
and branches `wave-a/<ID>`, and one integrator merged them. All packages finished with status done and
were merged with `--no-ff` without conflicts (A2 before A6, which builds on it). The per-package reports
are `plan/wave-a/A0.md` to `A8.md`; the contract is `ue_port/CONTRACT.md`.

## What each package delivered

| Package | Delivered |
|---|---|
| A0 | `ue_port/CONTRACT.md` (layout, transport, protocol v1, trajectory frame "PTTR", image frame "PTIM", file ownership, Python API) and the `ptserver` skeleton |
| A1 | `import pooltool` and everything the server uses load no `panda3d` or `direct` module (85 before, 0 now); `interact`, `Game`, `show`, `SystemRender` and the image renderers load lazily; new `pooltool/resources.py`; `system/render.py` still needs Panda3D |
| A2 | `Match` plays all five game types through pooltool's rulesets; handlers `new_game`, `place_cue_ball`, `call_shot`, `shoot`, `replay`; warm-up shots; `--numba-cache-dir`, `--log-file` |
| A3 | pocket drops and off-table tails as extra samples with the POCKETED and LEFT_TABLE flags; `sample_track`; five golden shots in `ue/fixtures` |
| A4 | `ue/PoolToolCore`: C++20 without Unreal headers, exceptions or RTTI (frame codecs, axis conversion, playback), 51 tests; `ue/drafts/PoolToolUE` protocol structs, checked only against stand-in headers |
| A5 | `ptserver/geometry.py` reads the table box from the `.glb` models without Panda3D, carom table data with diamonds, `camera_json`; HTML and PNG mockups in `ue/mockups` |
| A6 | sessions saved per shot before each answer, resume through `hello` with a session id, exact rollback of a failing shot, clean stop on signals |
| A7 | `pt.show(..., backend="unreal")` or `POOLTOOL_FRONTEND=unreal` goes to `ptserver.viewer.show`; `launch.unreal_executable` and a Python stand-in for Unreal |
| A8 | `frames.render`, `export_frames` and `write_images` for all six of pooltool's image formats |

The integrator then fixed what only showed up together (commit 0c2a751f): `geometry.py` pulled in Panda3D
through `pooltool.ani.constants`; pocket drops run past `System.t`, so three tests and the C++ draft smoke
test follow the longest sample; one fixture was regenerated with A5's table box; only `POOLTOOL_FRONTEND`
switches `pt.show`; `--session-dir` became a server option; `tests/ptserver/conftest.py` keeps test
sessions in a temp folder; `tests/ptserver/test_integration.py` (7 tests) was added; ptserver is version
0.2.0, protocol still version 1. Commit 0e07b94c keeps `pooltool.resources` out of the API reference.

## Checks (mains power)

| Check | Result |
|---|---|
| `python -m pytest -q -p no:cacheprovider` | 2530 passed, 1 skipped (the opt-in cold-start measurement) in 52.5 s |
| `python -m pytest tests/ptserver -q` | 190 passed, 1 skipped |
| `import pooltool` plus every `ptserver` module | no `panda3d` or `direct` module loaded; `import pooltool` 0.83 to 0.87 s |
| `cmd /c ue\PoolToolCore\build_tests.cmd` (MSVC 14.50) | 51 passed, 0 failed |
| `cmd /c ue\drafts\syntax_check\check_drafts.cmd` | 10 passed |
| `python -m ruff format --check` / `ruff check` on the changed files | clean |
| `python -m pyright -p pyrightconfig.ci.json --pythonpath .venv/Scripts/python.exe` | 0 errors |

## Measurements

Server start, from process start (`python -m ptserver`):

| Case | Port line | Ready |
|---|---|---|
| empty numba cache | 0.98 s | 26.0 s |
| first start after that | | 5.2 s |
| filled cache (3 runs) | 0.90 to 1.00 s | 2.39 to 2.48 s |

Shoot to shot sent, first shot of a fresh game, 3 m/s, rules on, including the session write:

| Game type | Time | Frame |
|---|---|---|
| eight-ball break | 78 to 336 ms | 0.23 to 0.25 MB |
| nine-ball break | 28 to 32 ms | 0.17 to 0.21 MB |
| three-cushion | 7.3 to 9.1 ms | 53 kB |
| snooker break | 101 to 153 ms | 0.65 MB |
| sum to three | 6.4 to 6.8 ms | 54 kB |

Simulation dominates and grows with the number of events in the random rack.
Encoding (`python -m ptserver.trajectory bench`, best / median): three-cushion shot, 2070 samples,
66,376 bytes: 0.97 / 0.98 ms; 16-ball break, 9819 samples, 314,864 bytes: 4.58 / 4.65 ms.

## What waves B and C must know

- Starting the server (C1): `python -m ptserver --once --log-file F --numba-cache-dir <at most 99 characters>`;
  read only the single port line from stdout. Without `--log-file`, drain stderr, or the server stops when
  the pipe is full.
- Resume after a crash (C1): `hello` with the session id; a `state` with `resumed: true` follows `welcome`.
- Playback (C2): a shot ends at its largest sample time, which a pocket drop can put after `duration`;
  flagged balls are hidden only after their last sample.
- Fixtures (C2): tolerances 0.01 cm per axis and 1 - |dot| <= 1e-4; regenerate with
  `python -m ptserver.trajectory fixtures`.
- Carom tables (C3): `model` is null, a `carom` block comes along, and the box includes the rails.
- Viewer (C13): answer `show` with `ack` on Esc and stay connected; quit when the connection closes.
- Export (C14): frame count N = floor(t_end * fps + 1e-9) + 1; frames arrive in parts, indices from 0, no gaps.
- Drafts (B1, C1): `ue/drafts` has never been compiled against Unreal; `ue/drafts/README.md` has the checklist.

## Open points

- The `ue/drafts` structs do not carry the optional fields wave A added yet (session, resumed,
  table_geometries, game_defaults, cushion_width, cushion_height, diamonds, carom, camera up); the smoke
  test lists them.
- Nothing on the Unreal side has been compiled against Unreal; viewer and export ran only against fakes.
  The C++ golden test parses and re-encodes the fixtures but does not compare them with `.expected.json` yet.
- No window was opened: `pt.show(system)` with Panda3D and `run-pooltool` should be started once by a person,
  because A1 and A7 changed how the interface loads.
- A1: `system/render.py` still needs Panda3D; `from pooltool import *` still loads it; docs not built.
- A2: racks are random, no seed in `new_game`; pocket games on a carom table are impossible, so the menu
  must not offer them.
- A6: resume re-simulates every shot; sessions are never deleted; resuming a finished game is untested;
  one client assumed.
- A5: carom rail, slate, leg and colour values are placeholders for C3; the settings mockup leaves out
  Debug Visualizations, Maximum Lights and Inactive Frame Rate.
- A8: an Unreal export can be a few frames shorter than the Panda3D one (FrameStepper's trailing buffer).
