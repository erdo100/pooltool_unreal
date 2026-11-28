# Contract for the Unreal port

This file fixes what the packages of the Unreal port rely on: where files live, who
owns them, how Python and Unreal talk, and the Python functions other packages call.
The plan behind it is `plan/unreal_port_plan.html`.

**Changing this contract.** A package that needs a change describes it in its report
under `needs_from_others`; the integrator edits this file. Two kinds of change are
allowed without a new protocol version, provided this file is updated in the same
commit: a new optional field, and a new message type. Renaming or removing a field,
or changing a unit or meaning, makes protocol 2.

The reference implementation of sections 2 to 5 is `ptserver/protocol.py`,
`ptserver/server.py`, `ptserver/game.py`, `ptserver/session.py`,
`ptserver/trajectory.py` and `ptserver/frames.py`; the tests in `tests/ptserver/` pin it
down. Where this text and the code disagree, say so in your report; do not quietly
follow either.

*Wave A merged on 2026-11-28* (merge commits on `unreal`, reports in `plan/wave-a/`):
the optional fields, rules and functions the packages added are recorded below.

---

## 1. Repository layout

| Path | What |
|---|---|
| `ptserver/` | Top-level Python package, the game server. Run as `python -m ptserver`. |
| `ptserver/requirements.txt` | ptserver's dependencies beyond pooltool's (`websockets`). `pyproject.toml` and `uv.lock` are **not** edited: CI runs `uv sync --frozen`. |
| `tests/ptserver/` | pytest tests of ptserver, one file per package: `test_<topic>.py`; `conftest.py` sends the sessions of every test to a temporary folder. |
| `tests/test_no_panda3d_import.py` | That `import pooltool` and everything the server uses load no Panda3D (A1). |
| `ue/PoolToolCore/` | Engine-independent C++ (standard C++20, no Unreal headers): trajectory and image frame codecs, the coordinate conversion of section 4.4, trajectory sampling and interpolation. |
| `ue/PoolToolUE/` | The Unreal project (UE 5.8): module `PoolToolUE` (runtime; A4's drafts live in `Source/PoolToolUE/{Public,Private}/Core`), module `PoolToolUEEditor`, `Config/`, `Scripts/` (editor Python that makes every asset; `Content/` is generated, not versioned). Layout, interfaces and file ownership of wave C: `ue_port/WAVE_C.md` (B1). |
| `ue/tools/` | PowerShell tools: `build.ps1`, `run_tests.ps1`, `editor_python.ps1`, `rebuild_assets.ps1`, `prefill_ddc.ps1`, `lock.ps1`; `make_protocol_samples.py` writes `ue/fixtures/protocol/` (B1). |
| `ue/fixtures/` | Golden shots: `<name>.json` (the `shot` message as sent), `<name>.pttr` (its trajectory frame), `<name>.expected.json` (positions and rotations in Unreal units at fixed times). Unreal's tests compare against them. |
| `ue/mockups/` | HTML mockups of HUD, menus and viewer (with PNG renders for the user). |
| `ue_port/CONTRACT.md` | This file. |
| `plan/wave-a/<ID>.md` | One report per package. |

Python code follows pooltool's checks: `ruff format`, `ruff check`, `pyright`
(run with `--pythonpath .venv/Scripts/python.exe`), `pytest`. Everything is English.

---

## 2. Transport

- **Python is always the WebSocket server; Unreal is always the client.**
- The server binds to **127.0.0.1 only** (no firewall prompt, nothing reachable from
  the network). The port is **0 by default**, so the system picks a free one.
- `python -m ptserver [--port N] [--mode game|viewer|export] [--once] [--no-warmup]
  [--numba-cache-dir DIR] [--session-dir DIR] [--log-file FILE] [--log-level LEVEL]`
  prints exactly **one line to stdout**, `PTSERVER_PORT=<n>`, once it listens.
  Everything else (logs, warnings, stray prints) goes to stderr, or with `--log-file`
  to that file (appended, line-buffered). `--once` stops the server when the first
  client that said `hello` disconnects; Unreal uses it in game mode, so no orphaned
  server outlives a crashed game.
- **The parent must read the server's stderr continuously, or start it with
  `--log-file`** (stderr may then go to NUL). With stderr piped and never read, the
  server stops answering once the pipe is full (4 KB on Windows, after about 19
  `new_game`s in A2's test). stdout carries only the port line.
- `--numba-cache-dir DIR` sets `NUMBA_CACHE_DIR` (an existing `NUMBA_CACHE_DIR` is
  otherwise used as is; without either, numba caches next to pooltool's sources). On
  Windows without long paths the folder must be **at most 99 characters**: numba adds
  up to about 155 below it, and beyond 259 every `simulate` fails, not only the cache.
  The server warns at start about a longer folder. A packaged game uses a short,
  writable folder such as `%LOCALAPPDATA%\pt\nc` and fills it with one start at
  install time (C10).
- `--session-dir DIR` sets `POOLTOOL_SESSION_DIR`, the folder of saved games (section
  3.3, "Sessions"); an empty value switches saving off.
- **pooltool's settings folder** (wave E): unless `POOLTOOL_CONFIG_DIR` is set (and not
  empty), `python -m ptserver` sets it to `%LOCALAPPDATA%\pooltool_unreal\pooltool_config`
  (`~/.local/share/pooltool_unreal/pooltool_config` elsewhere) before pooltool is
  imported, so the server never shares `~/.config/pooltool` with another pooltool on the
  machine (pooltool moves a `resolver.yaml` of another version aside and writes its
  own). The checkout's venv sets it to the checkout's `.pooltool_config`.
- **Web pages are refused** (wave E): binding to 127.0.0.1 does not keep out a page in
  the user's browser (CORS does not apply to WebSockets), and browsers always send an
  `Origin` header. A handshake whose `Origin` is `null` or has a scheme (`http://...`) is
  answered with HTTP 403 unless it carries the header `X-PtServer-Client` (any value),
  which a page cannot add to a WebSocket handshake. Unreal's libwebsockets client sends
  `Origin: http://127.0.0.1` and that header (`PtProtocol::ClientHeader`); Python clients
  send no `Origin`; both connect. Error messages name `~` instead of the user's home
  folder.
- SIGINT, SIGTERM and (Windows) Ctrl+Break stop a game server cleanly: the session is
  written once more, connections close, the exit code is 0.
- Unreal's command line: `-PtServer=ws://127.0.0.1:<port> -PtMode=game|viewer|export`.
  - **Game mode:** Unreal starts the server itself: `python -m ptserver --once` (the
    Python executable from `-PtPython=<path>` or Unreal's packaging config, C1/C10),
    reads stdout until the `PTSERVER_PORT=` line (give up after 30 s), and connects. If
    `-PtServer` is given, Unreal connects there instead and starts nothing (a server
    started by hand, for development); after a lost connection it connects to the same
    URL again and sends `hello` with the running game's `session` (C1).
  - **Viewer and export mode:** the Python script starts the server in-process
    (`serve_in_background`) and launches Unreal (`launch_unreal`), which gets
    `-PtServer` and `-PtMode`. Unreal stays connected between requests and **quits when
    the connection closes**.
- WebSocket settings, both sides: no compression (`permessage-deflate` off); messages
  up to **256 MiB** (`protocol.MAX_MESSAGE_BYTES`); no keep-alive pings are needed (a
  peer that dies closes the TCP connection on localhost).
- **Each message is one WebSocket frame** (no continuation frames): Unreal's engine
  WebSocket hands its client raw frames without marking where a fragmented message
  ends, so Unreal reads one frame as one message (C1). ptserver never fragments; a
  server that would must not.
- Before numpy is imported, `python -m ptserver` sets `OPENBLAS_NUM_THREADS`,
  `MKL_NUM_THREADS`, `OMP_NUM_THREADS` and `NUMEXPR_NUM_THREADS` to 1 unless set.
- The server imports pooltool before it listens (the port line comes about 1.1 s after
  the start on this laptop), then warms up in a worker thread: one shot per game type
  and one 3D shot through simulation, encoding and rules. That takes about 27 s with
  an empty numba cache and 2.4 to 2.9 s with a filled one (3.9 to 5.8 s on the first
  start after the cache was written). `welcome` says whether it is done (`ready`); if
  not, one `ready` message follows when it is. Requests are served meanwhile; the
  first shot is just slow.

---

## 3. Protocol v1

### 3.1 Envelope and rules

Every message is **one JSON object in one WebSocket text message**.

| Key | Type | Meaning |
|---|---|---|
| `type` | string | One of the message types below. Always present. |
| `id` | integer ≥ 1 | Set on a **request**. Each side numbers its own requests per connection, starting at 1. |
| `re` | integer | Set on an **answer**: the `id` of the request it answers. An answer has no `id`. |
| `binary_follows` | integer ≥ 1 | The next *n* WebSocket messages are binary and belong to this message. The sender sends nothing else in between. |
| `more` | boolean | On an answer in several parts: `true` on every part but the last. Absent means `false`. |

- Field names are `snake_case`. These five keys are never used as field names.
- JSON numbers only: **no NaN or infinity** (Python refuses to send them).
- Receivers **ignore unknown fields**.
- A message that is not a JSON object with a string `type` gets `error`
  `bad_message`. An unknown `type` gets `error` `unknown_type` (with `re` if it had an
  `id`). Before a successful `hello`, everything but `hello` gets `not_allowed`.
- Requests from one client are handled **one after another, in order**.
- An answer (`re` set) that no request waits for is dropped with a log line.
- Messages without `id` and `re` are events: `ready`, and the `state` that follows a
  `shot`.

### 3.2 Common types

| Name | JSON | Meaning |
|---|---|---|
| `Vec2`, `Vec3` | `[x, y]`, `[x, y, z]` numbers | Metres, pooltool's axes (section 4.4). |
| `BallId` | string | pooltool's ball id: `"cue"`, `"1"` … `"15"`, `"white"`, `"yellow"`, `"red"`, the snooker ids. At most 32 bytes in UTF-8. |
| `GameTypeName` | string | A `pooltool.GameType` member **name**: `EIGHTBALL`, `NINEBALL`, `THREECUSHION`, `SNOOKER`, `SUMTOTHREE`. |
| `TableName` | string | A `pooltool.objects.table.collection.TableName` member **name**: `SEVEN_FOOT_SHOWOOD`, `SNOOKER_GENERIC`, `BILLIARD_WIP`, `SUMTOTHREE_WIP`. |
| `Player` | `{"name": string}` | |
| `Event` | `{"time": s, "type": string, "agents": [{"id": string, "type": string}]}` | `type` is the `EventType` value (`ball_ball`, `ball_linear_cushion`, `ball_circular_cushion`, `ball_pocket`, `stick_ball`, `ball_table`, `ball_off_table`, `spinning_stationary`, `rolling_stationary`, `rolling_spinning`, `sliding_rolling`, `none`); agent `type` is the `AgentType` value (`null`, `cue`, `ball`, `pocket`, `linear_cushion_segment`, `circular_cushion_segment`). Events are in time order. |
| `Ball` | `{"id": BallId, "pos": Vec3, "motion": int, "on_table": bool, "radius": m, "ball_set": string\|null}` | `motion` is pooltool's motion state: 0 stationary, 1 spinning, 2 sliding, 3 rolling, 4 pocketed, 5 airborne, 6 off table (pooltool's `off_table`; only with 3D physics). `ball_set` is the pooltool `BallSet` name (the model is `<ball_set>/<id>`). |
| `ShotBall` | `{"id": BallId, "radius": m, "ball_set": string\|null}` | A ball of a shot sent without game state (viewer, export). |
| `TableGeometry` | object, below | |
| `Camera` | object or `null`, below | `null`: Unreal's default view of the table. |
| `ShotHeader` | object, below | The JSON part of a shot; its trajectory frame follows as binary. |

**`TableGeometry`** (A5 fills it in; `ptserver.geometry.table_geometry`)

| Field | Type | Meaning |
|---|---|---|
| `table_type` | string | `POCKET`, `BILLIARD`, `SNOOKER` or `OTHER`. |
| `model` | string or null | pooltool's model folder (`seven_foot_showood`, `snooker_generic`); JSON `null` (never the string `"null"`) means no model: Unreal builds the table procedurally from this object (the carom tables `BILLIARD_WIP` and `SUMTOTHREE_WIP`). |
| `w`, `l` | m | Playing surface: `0 ≤ x ≤ w`, `0 ≤ y ≤ l`, at `z = 0`. |
| `height` | m | Playing surface above the floor. |
| `lights_height` | m | Lights above the playing surface. |
| `box` | `{x_min, x_max, y_min, y_max, top, floor}` m | Outer extent with rails; `top` is the rail top, `floor` = −`height`. Pool and snooker: measured from the `.glb` model (equal to Panda3D's `TableRender.bounding_box()` within 1e-4). Carom: includes the procedural rails (`cushion_width` + 0.10 m outside the playing surface, `top` 8 mm above the cushion nose), so it is larger than the bare plane pooltool's Panda3D front end uses. |
| `cushions` | `{"linear": [{id, p1: Vec3, p2: Vec3, nose_radius}], "circular": [{id, center: Vec3, radius}]}` | pooltool's cushion segments; `z` of `p1`/`p2` is the nose height. |
| `pockets` | `[{id, center: Vec3, radius, depth}]` | Empty for carom tables. |
| `cushion_width` | m, optional | Playing surface edge to the rail. |
| `cushion_height` | m, optional | Cushion nose above the cloth. |
| `diamonds` | `{"long": [y], "short": [x], "offset": m}`, optional | Sights on the rail top; `offset` outside the cushion line (left rail at `x = −offset`, right rail at `x = w + offset`, likewise for `y`). |
| `carom` | object, optional | Only when `model` is `null`: `cushion_profile` (polyline of `[distance outwards, height]`, `(0, 0)` is the surface edge at the cloth), `rail_width`, `rail_top`, `slate_thickness`, `apron_depth`, `leg_size`, `leg_inset`, `diamond_radius`, colours `cloth`, `rail`, `diamond` (RGB 0 to 1). Only the surface, cushion height and nose radius come from pooltool; the rest are A5's design choices that C3 may change. |

**`Camera`**: `{"position": Vec3, "look_at": Vec3, "up": Vec3, "fov": degrees}`;
`up` (the camera's up direction, which matters for the overhead view) and `fov`
(horizontal) are optional; Unreal's default if absent. pooltool's `CameraState`
becomes this object through `ptserver.geometry.camera_json` (A5), which composes the
fixation and camera nodes and converts Panda3D's 30° vertical field of view to a
horizontal one at the window's aspect ratio (46.5° at 1.6).

**`ShotHeader`**

| Field | Type | Meaning |
|---|---|---|
| `index` | int | Game: position in the session's shot history, from 0. Viewer and export: position in the collection shown. |
| `dt` | s | Nominal sample spacing of the trajectory frame. |
| `duration` | s | Time of the shot's last event (`System.t`). Tails of pocket drops may run longer; see 4.3. |
| `events` | `[Event]` | Every event of the shot. |
| `table` | `TableGeometry` | Only in `show` and `render_frames` (in game mode `state` carries the table). |
| `balls` | `[ShotBall]` | Only in `show` and `render_frames`. |

### 3.3 Messages

Direction: U = Unreal, P = Python. "Answer" names the message that carries `re`.

| Type | Direction | Kind | Answer |
|---|---|---|---|
| `hello` | U → P | request | `welcome`, or `error` |
| `welcome` | P → U | answer | |
| `ready` | P → U | event | |
| `new_game` | U → P | request | `state` |
| `state` | P → U | answer or event | |
| `place_cue_ball` | U → P | request | `ack` |
| `call_shot` | U → P | request | `ack` |
| `shoot` | U → P | request | `shot` (+ 1 binary), then a `state` event |
| `shot` | P → U | answer | |
| `replay` | U → P | request | `shot` (+ 1 binary) |
| `show` | P → U | request | `ack` when the user closes the viewer |
| `render_frames` | P → U | request | `frames`, in parts |
| `frames` | U → P | answer, in parts | |
| `ack` | both | answer | |
| `error` | both | answer or event | |

**`hello`** (U → P, request)

| Field | Type | |
|---|---|---|
| `protocol` | int | 1. Another number: `error` `protocol_mismatch`, then the server closes the connection. |
| `mode` | `"game"`, `"viewer"` or `"export"` | Must equal the server's mode, else `error` `not_allowed`. |
| `client` | string, optional | Free text, e.g. `"PoolToolUE 0.1"`; logged. |
| `session` | string, optional | Game mode: resume this saved game (see "Sessions" below). |

**`welcome`** (P → U, answer to `hello`)

| Field | Type | |
|---|---|---|
| `protocol` | int | 1 |
| `pooltool_version` | string | e.g. `"0.6.0"` |
| `ptserver_version` | string | |
| `mode` | string | The server's mode. |
| `ready` | bool | Warm-up done. If `false`, one `ready` event follows later. |
| `game_types` | `[GameTypeName]` | Game types the server offers. |
| `tables` | `[TableName]` | Tables the server offers. |
| `table` | `TableGeometry` or null | The current table, if there is one (a running or resumed game); otherwise `null`. |
| `ball_set` | string or null | Likewise. |
| `ball_radius` | m or null | Likewise. |
| `table_geometries` | `{TableName: TableGeometry}`, optional | Game mode: every table the server offers, so the menu can show them before `new_game`. |
| `game_defaults` | `{GameTypeName: {table_name, ball_set, ball_radius}}`, optional | Game mode: each game type's default table, ball set and radius. |
| `session` | string or null, optional | Game mode: the id of the running session, `null` before the first `new_game`. |
| `resumed` | bool, optional | Game mode: `true` when this `hello` resumed a session. |

**`ready`** (P → U, event): no fields. Sent at most once per connection, and only
after a `welcome` with `ready: false`.

**`new_game`** (U → P, request)

| Field | Type | |
|---|---|---|
| `game_type` | `GameTypeName` | |
| `table` | `TableName` or null | `null`: the game type's default table. |
| `players` | `[Player]` or null | `null`: pooltool's default players. |
| `enforce_rules` | bool, default `false` | pooltool's gameplay setting. |
| `three_dimensional` | bool, default `false` | 3D physics (pooltool's `three_dimensional`). |
| `cue_collision` | bool, default `true` | Stored and echoed; Unreal's cue enforces it (C4). |

Answer: `state`, with `table` and `session`. `players`: 1 to 8 unique, non-empty names
(scores are keyed by name); three-cushion needs 2 or 3. Any table may be combined with
any game type, as in pooltool; Unreal's menu should not offer a pocket game on a table
without pockets, which could never be called. The rack is pooltool's random one, so
two games are not alike.

**`state`** (P → U; answer to `new_game`, and an event after every `shot`)

| Field | Type | |
|---|---|---|
| `game_type` | `GameTypeName` | |
| `table_name` | `TableName` | |
| `table` | `TableGeometry` | Only in the answer to `new_game` (and after a resume). |
| `ball_set` | string or null | |
| `ball_radius` | m | |
| `settings` | `{enforce_rules, three_dimensional, cue_collision}` | As in effect. |
| `players` | `[Player]` | |
| `active_player` | int | Index into `players`. |
| `scores` | `{name: number}` | |
| `shot_number` | int | Shots played so far. |
| `inning` | int | pooltool's `turn_number`. |
| `balls` | `[Ball]` | Every ball, pocketed ones included (`on_table: false`). |
| `cue_ball` | `BallId` | The ball the active player strikes. |
| `ball_in_hand` | string | `NONE`, `ANYWHERE`, `BEHIND_LINE` or `SEMICIRCLE`. |
| `movable` | `[BallId]` or null | Balls the player may place; `null` means all. |
| `cueable` | `[BallId]` or null | Balls the player may strike; `null` means all. |
| `legal_targets` | `[BallId]` | pooltool's `hittable`. |
| `call_shot` | bool | Whether a call is required before `shoot`. |
| `ball_call`, `pocket_call` | string or null | The current call. |
| `game_over` | bool | |
| `winner` | string or null | Player name. |
| `log` | `[string]` | Ruleset messages since the previous `state`, for the HUD. |
| `session` | string, optional | In the answer to `new_game` and after a resume: the session id. |
| `resumed` | bool, optional | `true` in the `state` that follows a resuming `hello`. |

`shot_number` counts every shot played (pooltool's own counter stops at game over).

**`place_cue_ball`** (U → P, request): `ball` (`BallId` or null: the state's
`cue_ball`), `pos` (`Vec2`, m). Answer `ack`: `ok` (bool), `reason` (string, empty
when `ok`), `pos` (`Vec3`: as placed, the server sets `z`; if not `ok`, where the ball
still is). If not `ok`, nothing changed. Without ball in hand or after game over:
`error` `not_allowed`; an unknown ball: `not_found`. `ok: false` when the ball is not
in `movable`, is pocketed or off the table, lies outside the cushions (closer than
its radius to an edge), outside the ruleset's ball-in-hand area (`BEHIND_LINE`:
`y ≤ l/4`; `SEMICIRCLE`: the D from pooltool's snooker spots, centred on the brown
spot, radius half the green-to-yellow distance, behind the baulk line; `ANYWHERE`:
the whole surface), or touches another ball (pooltool's own overlap test, touching
counts).

**`call_shot`** (U → P, request): `ball` (`BallId`), `pocket` (pocket id). Answer
`ack`: `ok`, `reason`. `error` `not_allowed` when the shot needs no call (or the game
is over); `not_found` for an unknown ball or pocket; `ok: false` for a ball that is not
a legal target or not on the table. A call adds a `log` line.

**`shoot`** (U → P, request)

| Field | Type | |
|---|---|---|
| `V0` | m/s, 0 < `V0` ≤ 15 | Cue speed at impact. Required. |
| `phi` | degrees | pooltool's aim angle: 0 toward +x, 90 toward +y (the foot rail). Required; echoed in `cue` normalised to [0, 360). |
| `theta` | degrees, 0…90 | Cue elevation; 0 is level. Required. |
| `a`, `b` | −1…1, `a² + b² ≤ 1` | pooltool's contact point: `a` side spin (+1 the ball's left side), `b` top/bottom (+1 the top). Required (pooltool's stick-ball model takes `sqrt(1 − a² − b²)`). |
| `cue_ball` | `BallId` or null, optional | `null` or absent: the state's `cue_ball`. |

Answer: `shot` with one trajectory frame, then a `state` event with the position
for the next shot. The checks, in this order (wave E: the text follows ptserver):
`not_allowed` before `new_game`; then the stroke's fields, so a malformed `V0`, `phi`,
`theta`, `a` or `b` is `invalid_field` even while a call is missing; then `not_allowed`
after `game_over` or while a required call is missing; then the `cue_ball`: unknown is
`not_found`, one that may not be struck (not in `cueable`) or is off the table is
`invalid_field`. If `simulate` or the ruleset fails, the answer is `internal` and the
game is exactly as before the request, so the same shot can be sent again. If the
connection closes while the shot is simulated, the server finishes and saves it before
it answers anything else (a resume then reports it in `shot_number`).

**`shot`** (P → U, answer to `shoot` or `replay`): `ShotHeader` fields, plus

| Field | Type | |
|---|---|---|
| `binary_follows` | 1 | The trajectory frame (section 4). |
| `cue` | `{V0, phi, theta, a, b, cue_ball}` | The stroke as simulated. |
| `result` | object | `player` (name), `legal` (bool), `reason` (string), `turn_over` (bool), `game_over` (bool), `winner` (name or null), `score` (`{name: number}` after the shot), `potted` (`[BallId]` pocketed in this shot), `next_player` (index). Fouls are `legal: false` with the `reason`. |
| `replay` | bool | `true` when answering `replay`. |

**`replay`** (U → P, request): `shot_index` (int). Answer: the same `shot` as
originally sent, with `replay: true`; no `state` follows. Unknown index: `error`
`not_found`.

**`show`** (P → U, request, viewer mode)

| Field | Type | |
|---|---|---|
| `title` | string | An empty string means no title. |
| `camera` | `Camera` or null | |
| `parallel` | bool | Start in parallel mode (all shots at once). |
| `shots` | `[ShotHeader]` | With `table` and `balls`. Unreal starts at `shots[0]`, as pooltool's `ShotViewer` does. |
| `binary_follows` | int | One trajectory frame per shot, in the order of `shots`. |

Answer: `ack` (no fields) once the user closes the viewer (Esc); `pt.show()` returns
then. Unreal stays connected, and the next `pt.show()` reuses it. If Unreal
disconnects instead (the window was closed, or it crashed), `pt.show()` returns too and
the next one starts Unreal again. A shot that was not simulated is sent standing still
(two samples per ball at `t = 0`).

**`render_frames`** (P → U, request, export mode)

| Field | Type | |
|---|---|---|
| `shot` | `ShotHeader` | With `table` and `balls`. |
| `binary_follows` | 1 | The shot's trajectory frame. |
| `width`, `height` | px | |
| `fps` | frames per simulated second | |
| `camera` | `Camera` or null | |
| `gray` | bool | 1 channel instead of 3. |
| `hud` | bool, default `false` | Draw the HUD into the frames. |

Frame *i* shows the scene at `t = i / fps`, from `t = 0` to the end of playback
(section 4.3): `N = floor(t_end · fps + 1e-9) + 1` frames, where `t_end` is the largest
sample time of any ball in the trajectory frame (pocket drops included); the `1e-9`
keeps the last frame of an exact multiple, and Unreal computes `N` the same way.
pooltool's `FrameStepper` adds a trailing buffer known only inside Panda3D; that is
not reproduced, so an Unreal export can be a few frames shorter than a Panda3D one.

**`frames`** (U → P, answer to `render_frames`, in parts): `count` (int, the image
frames in this part), `binary_follows` (= `count`, omitted when 0), `more` (bool).
Frame indices run from 0 without gaps across the parts, and each image has the
requested size and channels; Python checks all of it.

**Sessions** (game mode, A6). Every `new_game` starts a session with an id such as
`20261128-153012-9f3a1c` (letters, digits, `_`, `-`, at most 64), saved in a folder of
its own: the rack as dealt (`initial.msgpack`), one `shot_NNNNN.msgpack` per shot
(pooltool's `System.save`) and `session.json` (game parameters, every stroke, and the
placements and calls before each shot). Files are written atomically **before** the
`shot`, `ack` or `state` that reports them is sent; a write failure is logged and never
fails the game. The folder is `Server.state["session_dir"]`, else
`POOLTOOL_SESSION_DIR` (`--session-dir`; empty switches saving off), else
`%LOCALAPPDATA%\pooltool_unreal\sessions` (`~/.local/share/pooltool_unreal/sessions`
elsewhere). Sessions are never deleted by the server.

To resume after a lost connection or a restarted server, Unreal sends `hello` with
`session`. The server rebuilds the game by replaying the saved strokes from the saved
rack (one simulation per shot played) and checks the last shot against its file. The
answer is `welcome` with `table`, `session` and `resumed: true`, then at once a `state`
event with `table`, `session` and `resumed: true`; if the welcome said `ready: false`,
`ready` follows later (wave E: the text follows ptserver, which sends the resumed state
before the warm-up ends; Unreal accepts both orders). If the
server already runs that session, nothing is rebuilt. Errors, after which the
connection stays open for a plain `hello`: `invalid_field` for a bad id, `not_found`
for an unknown session (or when saving is off), `internal` for a damaged one.

**`ack`** (both, answer): fields as given by the request above; for `show`, none.

**`error`** (both, answer or event)

| Field | Type | |
|---|---|---|
| `code` | string | `bad_message`, `unknown_type`, `protocol_mismatch`, `invalid_field`, `not_allowed`, `not_found`, `internal`. |
| `message` | string | For logs, English. |
| `re` | int, optional | The request it answers. |

A Python handler that raises answers `internal`; the connection stays open.

### 3.4 Flows

- **Game:** `hello` → `welcome` [→ `ready`] → `new_game` → `state` → repeatedly
  (`place_cue_ball` → `ack`)? (`call_shot` → `ack`)? `shoot` → `shot` + frame →
  `state`; any time `replay` → `shot` + frame. On a lost connection, Unreal restarts
  the server if needed and sends `hello` with the `session` of the running game →
  `welcome` [→ `ready`] → `state` (see "Sessions").
- **Viewer:** script: `serve_in_background("viewer")` → `launch_unreal(url,
  "viewer")` → `wait_for_client()` → `show` (+ frames) → `ack` → next `show` or
  `stop()`.
- **Export:** the same with `"export"` and `render_frames` → `frames` parts.

---

## 4. Binary trajectory frame

### 4.1 Layout (little-endian)

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 4 | char[4] | magic `PTTR` |
| 4 | 2 | uint16 | format version, 1 |
| 6 | 2 | uint16 | ball count *N* |
| 8 | 4 | float32 | `dt`, s (nominal) |
| 12 | 4 | uint32 | reserved, 0 |
| 16 | 40 · *N* | entries | per ball: `char[32]` id (UTF-8, zero-padded), `uint32` sample count, `uint32` flags |
| 16 + 40 *N* | | float32 | per ball, in entry order: count × 8 floats |

A sample is 8 float32: **`t, x, y, z, qw, qx, qy, qz`** (the plan said 7; a
quaternion needs 4). The frame ends exactly after the last sample.

Flags: bit 0 (`1`) `POCKETED`, the ball ends the shot in a pocket; bit 1 (`2`)
`LEFT_TABLE`, the ball leaves the table; bit 2 (`4`) `ABSENT`, the ball is not on the
table when the shot starts (its motion state at the start is pocketed or off table: gone
in an earlier shot), possibly together with `POCKETED` or `LEFT_TABLE`. Other bits are 0.
(`ABSENT` was added in wave D at C2's request: before it, a ball pocketed earlier showed
in its pocket during every later shot, and one that left the table earlier showed where
it had come to rest.)

### 4.2 Content

- `t` in seconds from the strike (`t = 0`); positions in metres, pooltool's axes,
  ball centre (on the cloth `z = R`).
- The rotation is a unit quaternion (w, x, y, z) **relative to the ball's orientation
  at the start of the shot**: the first sample is the identity. It is pooltool's own
  integration of the angular velocity (`ani.utils.as_quaternion`), applied in the
  world frame: `q_i = dq_i · q_{i-1}`.
- Pocket drops and balls leaving the table are **more samples of that ball** (A3):
  - **Pocket drop** (`POCKETED`): pooltool's pocket event puts the ball on the pocket
    floor at once. From the event on, the samples are replaced by a render-only fall:
    free fall in `z` to `−depth` (about 0.15 s), `x` and `y` easing from the rim to the
    pocket centre, spin kept until landing; the last sample is pooltool's pocketed
    state.
  - **Off-table tail** (`LEFT_TABLE`, 3D physics only): from the `ball_off_table`
    event, pooltool's own tail (`pooltool.ani.off_table.with_tail`): the exit state
    plus 1 s of flight, bounces and skid, against `geometry.table_box`.
  - Both feed back into nothing (the physics and rules do not see them), and both may
    run past the shot's `duration`.
- A ball's samples need not be evenly spaced, and `t` is non-decreasing (two equal
  neighbours can occur at the end). A ball that does not move may have as few as two
  samples. Balls are in the order of `system.balls`.
- Size: 32 bytes per sample; a 10 s shot at 100 Hz with 16 balls is about 0.5 MB.

### 4.3 Playback

Between neighbouring samples: positions linear, rotations slerp (shortest path).
Before a ball's first sample it holds the first, after its last it holds the last;
a ball with `POCKETED` or `LEFT_TABLE` is hidden after its last sample, and a ball with
`ABSENT` is hidden at every time. Playback ends
at the largest `t` of any ball (`t_end`), which may be later than `duration`. When two
neighbouring samples have the same `t`, the later one applies from that time on.
`ptserver.trajectory.sample_track` and `ue/PoolToolCore` (`Sampling.h`) implement
exactly this.

### 4.4 Axes and units: pooltool to Unreal

pooltool: metres, right-handed, `x` across the table (0 … `w`), `y` along it
(0 … `l`, from the head rail to the foot rail), `z` up, surface at `z = 0`.
Unreal: centimetres, left-handed, X forward, Y right, Z up.

Facing from the head rail toward the foot rail, pooltool's `x` is to the right and
`y` ahead, which is Unreal's Y and X. So the conversion swaps x and y (a mirror,
which is what turns right-handed into left-handed) and scales by 100:

```
Unreal.X = 100 · y        Unreal.Y = 100 · x        Unreal.Z = 100 · z
FQuat(X = −qy, Y = −qx, Z = −qz, W = qw)      // from pooltool (qw, qx, qy, qz)
yaw_unreal = 90° − phi                         // phi = 90° − yaw_unreal
```

Directions (normals, velocities) map like positions without the factor 100. A ball's
world rotation at time `t` is `Q(t) * Q_start` in Unreal's `FQuat` product (the right
operand is applied first), where `Q_start` is the ball's rotation when the shot
starts. Check: pooltool's +90° about `z` (`x` turns into `y`) becomes yaw −90° in
Unreal, which turns +Y (pooltool `x`) into +X (pooltool `y`). These formulas were
checked numerically against rotation matrices; A4 (`ue/PoolToolCore`) and C2 (the
player) implement exactly these, and the golden fixtures of A3 test them.

---

## 5. Binary image frame (export mode)

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 4 | char[4] | magic `PTIM` |
| 4 | 2 | uint16 | format version, 1 |
| 6 | 2 | uint16 | channels: 1 (gray) or 3 (RGB) |
| 8 | 4 | uint32 | width, px |
| 12 | 4 | uint32 | height, px |
| 16 | 4 | uint32 | frame index |
| 20 | w·h·c | uint8 | pixels, row-major, top row first, RGB order |

---

## 6. Ownership

Each package edits only its own files. Shared files are A2's; others ask through
`needs_from_others`. Tests: `tests/ptserver/test_<topic>.py` of the package; reports:
`plan/wave-a/<ID>.md`. Since the wave A merge the integrator owns `unreal`, this file,
`tests/ptserver/conftest.py` and `tests/ptserver/test_integration.py`, and may touch
any file to make the packages fit; the table says who answers for what in wave A.

| Package | Owns |
|---|---|
| A0 | `ue_port/CONTRACT.md` (afterwards the integrator), `tests/ptserver/test_skeleton.py`, `plan/wave-a/A0.md` |
| A1 decouple Panda3D | `pooltool/` (internals, so that `import pooltool` loads no Panda3D), **except** `pooltool/interact.py`; `pooltool/resources.py` (new); `tests/test_no_panda3d_import.py` (the contract had `tests/ptserver/test_decoupling.py`) |
| A2 game server | `ptserver/__init__.py`, `ptserver/__main__.py`, `ptserver/protocol.py`, `ptserver/server.py`, `ptserver/game.py`, `ptserver/requirements.txt`; `tests/ptserver/test_game_server.py` (the contract had `test_game.py` and `test_server.py`) |
| A3 shot export | `ptserver/trajectory.py`, `ue/fixtures/`; `tests/ptserver/test_trajectory.py` |
| A4 C++ drafts | `ue/PoolToolCore/`, `ue/drafts/` |
| A5 geometry and mockups | `ptserver/geometry.py`, `ue/mockups/`; `tests/ptserver/test_geometry.py`, `tests/ptserver/test_mockups.py` |
| A6 session | `ptserver/session.py` (shot history, persistence, resume, error handling); `tests/ptserver/test_session.py` |
| A7 viewer | `ptserver/viewer.py`, `ptserver/launch.py`, and of pooltool **only `pooltool/interact.py`** (where `pt.show` is defined); `tests/ptserver/test_viewer.py` |
| A8 frame export | `ptserver/frames.py`; `tests/ptserver/test_frames.py`, `tests/ptserver/fake_unreal_export.py` |

**The `pt.show` hook (A7).** `pooltool/interact.py` keeps its API and adds one keyword:
`show(*args, backend=None, **kwargs)`. With `backend="unreal"`, or without the argument
when the environment variable `POOLTOOL_FRONTEND` is `unreal` (any case), it hands over
to `ptserver.viewer.show(*args, **kwargs)`; `"panda3d"` or nothing set keeps pooltool's
own window and imports no `ptserver`. Any other value raises `ValueError` naming where
it came from. (A7 also read `POOLTOOL_VIEWER`; the merge kept only the contract's
name.) `interact.py` imports `pooltool.ani.animate` lazily (inside `show`, and `Game` /
`ShotViewer` through a module `__getattr__`), and `pooltool/__init__.py` takes
`interact`, `Game` and `show` lazily (A1), so `import pooltool` loads no Panda3D. The
Panda3D window settings are applied when the interface is first imported
(`pooltool/ani/globals.py`), no longer on `import pooltool`.

---

## 7. Python functions the packages rely on

All in `ptserver`, importable without Unreal, without a window and without Panda3D
(`tests/ptserver/test_integration.py` checks the last).

**`ptserver.protocol`** (A2): `PROTOCOL_VERSION`, `HOST`, `PORT_LINE_PREFIX`,
`MAX_MESSAGE_BYTES`, the envelope keys (`TYPE`, `ID`, `RE`, `BINARY_FOLLOWS`, `MORE`),
`Mode`, `MODES`, `MsgType`, `ErrorCode`, `ProtocolError(code, message)` (raise in a
handler to answer with `error`), `RemoteError` (Unreal answered with `error`),
`encode(msg) -> str`, `decode(text) -> dict`, `make(type, **fields) -> dict`,
`reply(request, type, **fields) -> dict`, `error(code, message, re=None) -> dict`,
`require(msg, name, kind)`, `optional(msg, name, kind, default)`.

**`ptserver.server`** (A2)

```python
Server(mode="game", *, port=0, warmup=None, once=False, install=True)
    .register(message_type, handler, *, replace=False)   # handler: async (Connection, Message) -> None
    .handlers: dict[str, Handler]
    .welcome_fields: list[Callable[[Connection], Mapping]]  # extra welcome fields
    .state: dict          # server-wide state for handlers (game, shots, session, session_dir)
    .mode, .port, .url, .ready, .connections, .addresses
    async .start() -> port; .stop(); .wait_stopped(); .wait_for_client() -> Connection
Connection
    .send(msg, binaries=())           # header, then the binaries, nothing in between
    .reply(request, msg, binaries=()) # sets re
    .send_error(code, message, re=None)
    .request(msg, binaries=(), timeout=None) -> Message        # Python asks Unreal
    .request_parts(msg, binaries=(), timeout=None) -> AsyncIterator[Message]
    .mode, .client, .state (per connection), .server
Message: .type, .id, .re, .data (dict), .binaries (list[bytes]), [key], .get(key)
INSTALLERS = ("ptserver.game", "ptserver.session", "ptserver.viewer", "ptserver.frames")
install_handlers(server)      # calls install(server) of each listed module that exists
serve_in_background(mode="viewer", *, port=0, warmup=None, install=True) -> BackgroundServer
BackgroundServer: .url, .port, .server, .loop, .run(coro, timeout=None),
                  .wait_for_client(timeout=None) -> Connection, .stop(), context manager
limit_blas_threads(); check_numba_cache_dir() -> str | None   # the warning, if any
main(argv=None) -> int        # python -m ptserver
```

Every handler module has `install(server: Server) -> None`, which registers its
handlers and welcome fields; the module is already listed in `INSTALLERS`, so no
package edits `server.py` to plug in. `ptserver.game` and `ptserver.session` install
only in game mode; viewer and export servers get no game handlers. Handlers run on the
event loop: heavy work (`simulate`, encoding a break) goes through `await
asyncio.to_thread(...)`. A handler module imports pooltool at its top, never lazily
inside a handler: pooltool's circular imports fail when two threads import it at once
(seen in A0's first live start).

**`ptserver.game`** (A2): `install(server)`, `warm_up()`, `Match` (one game without
networking: `state()`, `place_cue_ball()`, `call_shot()`, `check_stroke()`, `play()`,
`replay()`), `Stroke`, `PlayedShot`, `current_match(server)`, `MAX_V0` (15 m/s), `DT`.
The running game is `server.state["game"]` (a `Match`), its simulated shots
`server.state["shots"]` (`System`s as simulated, before the ruleset respots balls, so a
replay is byte-identical).

**`ptserver.session`** (A6): `install(server)` (wraps A2's handlers, takes over
`replay`, adds the clean shutdown), `session_dir(server=None)`, `history(match) ->
MultiSystem`, `load_history(root, session_id) -> MultiSystem`, `load_match(root,
session_id)`, `list_sessions(root)`, `save(server)`, `check_session_id(value)`,
`new_session_id()`, `Session`, `SESSION_DIR_ENV` (`POOLTOOL_SESSION_DIR`),
`SESSION_FILE`.

**`ptserver.trajectory`** (A3): `encode_shot(system, dt=DEFAULT_DT, box=None) -> bytes`
(pocket drops and off-table tails included; `box` defaults to `geometry.table_box` and
is only needed when a ball leaves the table), `decode_shot(data) -> Trajectory`
(`.version`, `.dt`, `.balls: dict[str, BallTrack]` with `.id`, `.flags`, `.samples` of
shape `(n, 8)` float32), `shot_tracks(system, dt, box)`, `ball_track(system, ball_id,
dt, box)`, `pocket_drop(system, ball_id, history, dt)`, `shot_header(system,
dt=DEFAULT_DT, index=0) -> dict`, `events_json(system) -> list[dict]`,
`ball_samples(ball, dt)` (plain motion, no tails), `encode_tracks(tracks, dt,
flags=None)`, `integrate_rotation(w, t)`, `sample_track(samples, t, flags=0)`
(playback of 4.3), `slerp`, `to_unreal_position`, `to_unreal_quat` (4.4),
`write_fixtures(out_dir)`, `benchmark()`, `BallFlag`, `DEFAULT_DT` (0.01 s).
CLI: `python -m ptserver.trajectory fixtures [--out DIR]` rebuilds `ue/fixtures/`
(rerun it whenever the trajectory, the table box or pooltool's physics changes; a test
says so), `python -m ptserver.trajectory bench` times `encode_shot`.

**`ptserver.geometry`** (A5): `table_geometry(table) -> dict` (a `TableGeometry`),
`table_box(table) -> pooltool.ani.table_box.TableBox` (without Panda3D, from the `.glb`
or the carom rails), `camera_json(camera_state | None, aspect_ratio=1.6) -> dict |
None`.

**`ptserver.viewer`** (A7): `show(shot_or_shots, title=None, camera_state=None, *,
parallel=False, executable=None, project=None, extra_args=(), dt=0.01, timeout=300)
-> None` (a `System`, a `MultiSystem` or a sequence of systems; `camera_state` a
pooltool `CameraState` or a protocol `Camera` dict; `title=None` is sent as `""`;
returns on `ack`, keeping Unreal for the next call, or when Unreal disconnects, which
ends the session), `close()` (ends the session; also runs at exit; Unreal still
running 10 s after its connection closed is killed), `show_message(...) -> (request,
frames)` (the `show` request without sending it), `install(server)`.

**`ptserver.launch`** (A7): `unreal_executable(executable=None) -> str`,
`unreal_command(server_url, mode, *, executable=None, project=None, extra_args=()) ->
list[str]`, `launch_unreal(...same...) -> Popen`. Unreal is found through
`executable`, else `POOLTOOL_UNREAL_EXE` (`FileNotFoundError` naming both when neither
is set, or when the file does not exist); an editor build also needs `project` or
`POOLTOOL_UNREAL_PROJECT`. A `.py` file stands in for Unreal and runs with the current
Python (the fakes in the tests, or a developer's debug client).

**`ptserver.frames`** (A8): `encode_image(pixels, index) -> bytes`,
`decode_image(data) -> (index, pixels (h, w, c))`, `render(system, size=(230, 144),
fps=30.0, camera_state=None, gray=False, *, hud=False, executable=None, project=None,
extra_args=(), connect_timeout=120, part_timeout=120, dt=0.01) -> NDArray[uint8]`
(the counterpart of `pooltool.ani.image.image_stack`: `(N, h, w, 3)`, gray `(N, h,
w)`), `export_frames(system, path, fmt, size, fps, camera, gray, *, hud, ext, prefix,
...) -> Path` and `write_images(images, path, fmt, *, fps, ext, prefix) -> Path`
(formats `FORMATS`: `zip`, `dir`, `hdf5`, `npy`, `gzip` through pooltool's
`ani/image/io.py`, `gif` through `pooltool.ani.image.gif`),
`expected_frame_count(t_end, fps)`, `install(server)`. Errors: `ValueError` for an
answer that does not match the request, `RuntimeError` when Unreal exits or closes
early, `TimeoutError`, `RemoteError` for Unreal's `error`.

---

## 8. Status after wave A

Working and tested in Python, against fakes of Unreal: transport, port line,
envelope, dispatch in order, errors, `hello` / `welcome` / `ready`; all five game
types with rules, ball in hand and calls; sessions with persistence, resume and
rollback; trajectory frames with pocket drops and off-table tails; table geometry and
camera conversion without Panda3D; the viewer and export flows. In C++
(`ue/PoolToolCore`, MSVC): the frame codecs, the axis conversion and playback, also
against the golden fixtures. Not yet met Unreal: everything on the Unreal side
and the viewer and export flows with a real Unreal. *Wave B (B1):* the drafts compile
in Unreal 5.8 as module `PoolToolUE` and pass the automation tests (golden fixtures,
axes against FQuat/FRotator, every protocol message through Unreal's JSON); see
`plan/wave-b/B1.md`.

*Waves C and D (D1):* the Unreal side is built (fourteen packages, `plan/wave-c/`) and
merged; the game (all five game types, with ball in hand, calls and fouls), `pt.show`
with `backend="unreal"` and the frame export in every format ran end to end against
ptserver with a real Unreal; see `plan/wave-d/D1.md`. Wave D added the trajectory flag
`ABSENT` (4.1, 4.3) and the transport notes of section 2.

*Wave D polish (D2 to D4, merged by D-merge):* no protocol change. D4 asked whether a
pocketed or off-table ball should stay visible after its last sample, as pooltool's own
renderer keeps a pocketed ball drawn; 4.3 stays as it is for now, because the ball's
resting centre (8 cm down) puts it into the cup floors of the table models (about 0.7 cm in
the pool cups, 2 cm in the snooker corners, D4's numbers). Showing it needs a rest depth
per table model in the drop and a new flag.
