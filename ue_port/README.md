# pooltool with an Unreal Engine front end

This is a copy of [pooltool](https://github.com/ekiefl/pooltool) (upstream base `57aa82b8`)
whose goal is to replace pooltool's Panda3D front end by a game made with Unreal Engine 5.8.
The game is written in C++. The physics and the rules stay in Python, where pooltool has
them, and run as a small local game server. The branch is `unreal`; everything for the port
is under `ptserver/`, `ue/` and `ue_port/`. Pooltool itself is changed only where the server
needs it: importing it no longer loads Panda3D (the interface and the renderers load on first
use), the settings folder can be chosen (`POOLTOOL_CONFIG_DIR`), and `pt.show` takes an
Unreal backend (`pooltool/interact.py`).

Status: playable. All five game types (eight ball, nine ball, three cushion, snooker, sum to
three) run end to end with rules, ball in hand, call shots and fouls, in a packaged game for
Windows. Nobody has yet played it with mouse and keyboard in a visible window over a longer
time, which is what `PLAYTEST.md` is for.

## The pieces

- **ptserver** (`ptserver/`, Python). A WebSocket server on 127.0.0.1 that wraps pooltool:
  it creates games, applies the rules, simulates every shot with pooltool's physics and sends
  the result to Unreal as a JSON message plus a compact binary trajectory frame (positions and
  rotations of every ball over time). It never draws anything and does not import Panda3D.
- **The Unreal project** (`ue/PoolToolUE/`, C++). The game: tables, balls and cue, cameras,
  HUD and menus, input and the stroke, playback of trajectories, ball in hand and call shot,
  sounds, and the game flow that ties them together. Every asset (tables, balls, materials,
  level, sounds) is made by an editor Python script, so `Content/` is not in git and is
  rebuilt from `ue/PoolToolUE/Scripts/`.
- **PoolToolCore** (`ue/PoolToolCore/`, C++). The engine-independent part: the codecs of the
  binary frames, the conversion between pooltool's axes and Unreal's, and trajectory sampling.
  It is compiled into the game and has its own tests that need no Unreal.
- **The tools** (`ue/tools/`, PowerShell and Python). Build, tests, offscreen screenshots,
  asset rebuild and packaging, with locks so several runs on one machine do not collide.
- **The bundled Python** (`ue/packaging/`). The packaged game carries its own Python runtime
  with pooltool and ptserver, so a player needs nothing installed.

The server is always the WebSocket server and Unreal always the client. In the game, Unreal
starts the server itself (`python -m ptserver --once`), reads the one line it prints
(`PTSERVER_PORT=<n>`), connects and says `hello`. When the game quits, or crashes, the server
ends with it. If the connection drops, the game starts a new server and resumes the running
game from the session that ptserver saves after every move. The protocol, with every message
and field, is `CONTRACT.md`.

The physics is pooltool's and is not reimplemented: Unreal only plays back what the server
computed. A shot is requested, simulated in Python (a fraction of a second to a few seconds,
plus a warm-up at the start), and then played at any speed, paused, rewound or scrubbed.

## Three ways in

1. **The game.** `PoolToolUE.exe` of the packaged build, or the project run from a checkout.
   Menus, five game types, settings. See `PLAYTEST.md` for playing and `BUILD.md` for building.
2. **The `pt.show` viewer.** `pt.show(system, backend="unreal")` (or `POOLTOOL_FRONTEND=unreal`)
   shows a simulated shot or a list of shots in the Unreal window, with next and previous shot
   and a parallel mode. The Python call blocks until the window is closed, like pooltool's own
   viewer. See `BUILD.md`, "pt.show".
3. **Frame export.** `ptserver.frames.export_frames(...)` (and `render(...)`, which returns the
   array) renders a shot offscreen in Unreal and stores the frames in pooltool's formats (zip of
   images, directory, hdf5, npy, gzip, gif), as `pooltool.ani.image` does with Panda3D. See
   `BUILD.md`, "Frame export".

## Where things are

| Path | What |
|---|---|
| `ptserver/` | The Python game server, viewer and export entry points |
| `tests/ptserver/` | Its tests (pytest) |
| `ue/PoolToolUE/` | The Unreal project: `Source/PoolToolUE/{Public,Private}/<Area>/`, `Scripts/` (asset scripts), `Config/` |
| `ue/PoolToolCore/` | Engine-independent C++ and its tests (`build_tests.cmd`) |
| `ue/fixtures/` | Golden shots and protocol samples that the tests compare against |
| `ue/tools/` | Build, test, screenshot, asset and packaging tools |
| `ue/packaging/` | The bundled Python runtime and the checks of the packaged game |
| `ue/mockups/` | HTML mockups of HUD, menus and viewer that the C++ follows |
| `ue_port/` | These documents |
| `plan/` | The plan and the reports of every work package (waves A to E) |

The areas under `Source/PoolToolUE/Private/` are `Link` (connection and server process),
`Playback`, `Table` (tables and balls), `Cue`, `Camera`, `HUD`, `Menu` and `Settings`, `Input`,
`Game` (the game flow), `BallInHand`, `CallShot`, `Viewer`, `Export`, `Audio`, `Perf`,
`Packaging`, `Core` and `Mock` (a fake server for tests and demos).

## Documents

- `BUILD.md`: from a fresh clone to a running and a packaged game.
- `PLAYTEST.md`: for a person trying the packaged game: keys, game types, what to look at.
- `CONTRACT.md`: the protocol and the layout of the files, the reference for anyone who
  writes a client or changes a message.
- `WAVE_C.md`: the commands of the tools, the locks, the project layout, demos, autoplay, the
  interfaces between the areas and the traps found so far.
- `plan/wave-d/SUMMARY.md`: the state after wave D, with frame times and open points.

## Known limits

- **Windows only.** The tools are PowerShell scripts, and the build was tried with Visual
  Studio 2026 (MSVC 14.50) and Unreal Engine 5.8 only.
- **Needs a GPU.** Rendering, screenshots and frame export use Direct3D 12 with Lumen. At
  1920 x 1080 the game ran at 62 to 71 fps at Epic quality and 120 to 140 fps at High on a
  laptop RTX 4070 (wave D), with little margin at Epic.
- **First start is slow.** The first time a server runs in a new place, pooltool compiles its
  numba code (about 90 seconds); the game shows a message meanwhile. Shaders of an uncooked
  project are compiled on demand.
- **Rare first-frame GPU crash.** In wave D, 3 of the first 17 launches after an asset rebuild
  crashed in the first frame (`DXGI_ERROR_DEVICE_HUNG`); none of the next 70 did. A guard is in
  the config (`r.Lumen.AsyncCompute=0`), but the cause is not proven. If a start dies, start again.
- **No sound heard yet.** The sounds are synthesised and scheduled from the shot's events, and
  tests check the schedule; every automated run is silent (`-NoSound`).
- **A pocketed or off-table ball disappears** after its last sample; it is not shown resting
  in the pocket.
- **No undo** (the protocol has none; the `z` key is shown in the help but does nothing).
- **Exported frames carry no HUD**; the `hud` argument exists but is not wired yet.
- **`pt.show` in parallel mode** does not dim the inactive shots, and "Table" off in the
  settings hides the whole table.
- **No camera-slot overlay**: slots 1 to 9 work, but nothing shows which one is chosen.
- **Several movable balls** (play without rules) end the turn at each placement.
- **Model table cloths** (pool teal, snooker lime) come from the models' textures and cannot be
  changed; only the carom tables have a cloth setting.
- **One game at a time, one player at the screen.** No network play, no gamepad, no saved-game
  menu (the server keeps a session only to resume after a lost connection).
- The contact shadow under a ball is a flat disc that ignores the lamp's position.
