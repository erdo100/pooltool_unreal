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
`ptserver/server.py`, `ptserver/trajectory.py` and `ptserver/frames.py`; the tests in
`tests/ptserver/test_skeleton.py` pin it down. Where this text and the code disagree,
say so in your report; do not quietly follow either.

---

## 1. Repository layout

| Path | What |
|---|---|
| `ptserver/` | Top-level Python package, the game server. Run as `python -m ptserver`. |
| `ptserver/requirements.txt` | ptserver's dependencies beyond pooltool's (`websockets`). `pyproject.toml` and `uv.lock` are **not** edited: CI runs `uv sync --frozen`. |
| `tests/ptserver/` | pytest tests of ptserver, one file per package: `test_<topic>.py`. |
| `ue/PoolToolCore/` | Engine-independent C++ (standard C++20, no Unreal headers): trajectory and image frame codecs, the coordinate conversion of section 4.4, trajectory sampling and interpolation. |
| `ue/drafts/` | Unreal-side C++ drafts (module `PoolToolUE`) written before Unreal is installed; wave B/C moves them into the Unreal project. |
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
- `python -m ptserver [--port N] [--mode game|viewer|export] [--once] [--no-warmup]`
  prints exactly **one line to stdout**, `PTSERVER_PORT=<n>`, once it listens.
  Everything else (logs, warnings, stray prints) goes to stderr. `--once` stops the
  server when the first client that said `hello` disconnects; Unreal uses it in game
  mode, so no orphaned server outlives a crashed game.
- Unreal's command line: `-PtServer=ws://127.0.0.1:<port> -PtMode=game|viewer|export`.
  - **Game mode:** Unreal starts the server itself: `python -m ptserver --once` (the
    Python executable from `-PtPython=<path>` or Unreal's packaging config, C1/C10),
    reads stdout until the `PTSERVER_PORT=` line (give up after 30 s), and connects. If
    `-PtServer` is given, Unreal connects there instead and starts nothing (a server
    started by hand, for development).
  - **Viewer and export mode:** the Python script starts the server in-process
    (`serve_in_background`) and launches Unreal (`launch_unreal`), which gets
    `-PtServer` and `-PtMode`. Unreal stays connected between requests and **quits when
    the connection closes**.
- WebSocket settings, both sides: no compression (`permessage-deflate` off); messages
  up to **256 MiB** (`protocol.MAX_MESSAGE_BYTES`); no keep-alive pings are needed (a
  peer that dies closes the TCP connection on localhost).
- Before numpy is imported, `python -m ptserver` sets `OPENBLAS_NUM_THREADS`,
  `MKL_NUM_THREADS`, `OMP_NUM_THREADS` and `NUMEXPR_NUM_THREADS` to 1 unless set.
- The server imports pooltool before it listens (about 1.7 s on this laptop), then
  compiles numba in a worker thread (the warm-up, about 20 s in a fresh tree).
  `welcome` says whether that is done (`ready`); if not, one `ready` message follows
  when it is. Requests are served meanwhile; the first shot is just slow.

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
| `Ball` | `{"id": BallId, "pos": Vec3, "motion": int, "on_table": bool, "radius": m, "ball_set": string\|null}` | `motion` is pooltool's motion state: 0 stationary, 1 spinning, 2 sliding, 3 rolling, 4 pocketed, 5 airborne. `ball_set` is the pooltool `BallSet` name (the model is `<ball_set>/<id>`). |
| `ShotBall` | `{"id": BallId, "radius": m, "ball_set": string\|null}` | A ball of a shot sent without game state (viewer, export). |
| `TableGeometry` | object, below | |
| `Camera` | object or `null`, below | `null`: Unreal's default view of the table. |
| `ShotHeader` | object, below | The JSON part of a shot; its trajectory frame follows as binary. |

**`TableGeometry`** (A5 fills it in; `ptserver.geometry.table_geometry`)

| Field | Type | Meaning |
|---|---|---|
| `table_type` | string | `POCKET`, `BILLIARD`, `SNOOKER` or `OTHER`. |
| `model` | string or null | pooltool's model folder (`seven_foot_showood`, `snooker_generic`); `null` means no model: Unreal builds the table procedurally from this object (the carom tables). |
| `w`, `l` | m | Playing surface: `0 ≤ x ≤ w`, `0 ≤ y ≤ l`, at `z = 0`. |
| `height` | m | Playing surface above the floor. |
| `lights_height` | m | Lights above the playing surface. |
| `box` | `{x_min, x_max, y_min, y_max, top, floor}` m | Outer extent with rails; `top` is the rail top, `floor` = −`height`. |
| `cushions` | `{"linear": [{id, p1: Vec3, p2: Vec3, nose_radius}], "circular": [{id, center: Vec3, radius}]}` | pooltool's cushion segments; `z` of `p1`/`p2` is the nose height. |
| `pockets` | `[{id, center: Vec3, radius, depth}]` | Empty for carom tables. |

A5 may add optional fields (cushion width, diamond positions, cloth colour).

**`Camera`**: `{"position": Vec3, "look_at": Vec3, "fov": degrees}`; `fov` is
horizontal and optional (Unreal's default if absent). pooltool's `CameraState`
becomes this object through `ptserver.geometry.camera_json` (A5).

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
| `table` | `TableGeometry` or null | The current table, if there is one (a resumed game); otherwise `null`. |
| `ball_set` | string or null | Likewise. |
| `ball_radius` | m or null | Likewise. |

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

Answer: `state`, with `table`.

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

**`place_cue_ball`** (U → P, request): `ball` (`BallId` or null: the state's
`cue_ball`), `pos` (`Vec2`, m). Answer `ack`: `ok` (bool), `reason` (string, empty
when `ok`), `pos` (`Vec3` as placed; the server sets `z`). If not `ok`, nothing
changed. Without ball in hand: `error` `not_allowed`.

**`call_shot`** (U → P, request): `ball` (`BallId`), `pocket` (pocket id). Answer
`ack`: `ok`, `reason`.

**`shoot`** (U → P, request)

| Field | Type | |
|---|---|---|
| `V0` | m/s, > 0 | Cue speed at impact. |
| `phi` | degrees | pooltool's aim angle: 0 toward +x, 90 toward +y (the foot rail). |
| `theta` | degrees, 0…90 | Cue elevation; 0 is level. |
| `a`, `b` | −1…1 | pooltool's contact point: `a` side spin (+1 the ball's left side), `b` top/bottom (+1 the top). |
| `cue_ball` | `BallId` or null | `null`: the state's `cue_ball`. |

Answer: `shot` with one trajectory frame, then a `state` event with the position
for the next shot. `error` `not_allowed` before `new_game`, after `game_over`, or
while a required call is missing.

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
| `title` | string | |
| `camera` | `Camera` or null | |
| `parallel` | bool | Start in parallel mode (all shots at once). |
| `shots` | `[ShotHeader]` | With `table` and `balls`. |
| `binary_follows` | int | One trajectory frame per shot, in the order of `shots`. |

Answer: `ack` (no fields) once the user closes the viewer (Esc); `pt.show()` returns
then. Unreal stays connected for the next `show`.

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
(section 4.3): `N = floor(t_end · fps) + 1` frames. A8 may align this with pooltool's
`FrameStepper` and then updates this paragraph.

**`frames`** (U → P, answer to `render_frames`, in parts): `count` (int, the image
frames in this part), `binary_follows` (= `count`, omitted when 0), `more` (bool).
Frame indices run from 0 without gaps across the parts.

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
  the server and starts again from `hello`; resuming the game is A6's (A6 adds the
  fields or the one message type it needs here).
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
`LEFT_TABLE`, the ball leaves the table. Other bits are 0.

### 4.2 Content

- `t` in seconds from the strike (`t = 0`); positions in metres, pooltool's axes,
  ball centre (on the cloth `z = R`).
- The rotation is a unit quaternion (w, x, y, z) **relative to the ball's orientation
  at the start of the shot**: the first sample is the identity. It is pooltool's own
  integration of the angular velocity (`ani.utils.as_quaternion`), applied in the
  world frame: `q_i = dq_i · q_{i-1}`.
- Pocket drops and balls leaving the table are **more samples of that ball** (A3);
  the skeleton does not write them yet.
- A ball's samples need not be evenly spaced, and `t` is non-decreasing (two equal
  neighbours can occur at the end). A ball that does not move may have as few as two
  samples. Balls are in the order of `system.balls`.
- Size: 32 bytes per sample; a 10 s shot at 100 Hz with 16 balls is about 0.5 MB.

### 4.3 Playback

Between neighbouring samples: positions linear, rotations slerp (shortest path).
Before a ball's first sample it holds the first, after its last it holds the last;
a ball with `POCKETED` or `LEFT_TABLE` is hidden after its last sample. Playback ends
at the largest `t` of any ball (`t_end`).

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

## 6. Ownership in wave A

Each package edits only its own files. Shared files are A2's; others ask through
`needs_from_others`. Tests: `tests/ptserver/test_<topic>.py` of the package; reports:
`plan/wave-a/<ID>.md`.

| Package | Owns |
|---|---|
| A0 | `ue_port/CONTRACT.md` (afterwards the integrator), `tests/ptserver/test_skeleton.py`, `plan/wave-a/A0.md` |
| A1 decouple Panda3D | `pooltool/` (internals, so that `import pooltool` loads no Panda3D), **except** `pooltool/interact.py`; `tests/ptserver/test_decoupling.py` |
| A2 game server | `ptserver/__init__.py`, `ptserver/__main__.py`, `ptserver/protocol.py`, `ptserver/server.py`, `ptserver/game.py`, `ptserver/requirements.txt`; `tests/ptserver/test_game.py`, `test_server.py` |
| A3 shot export | `ptserver/trajectory.py`, `ue/fixtures/`; `tests/ptserver/test_trajectory.py` |
| A4 C++ drafts | `ue/PoolToolCore/`, `ue/drafts/` |
| A5 geometry and mockups | `ptserver/geometry.py`, `ue/mockups/`; `tests/ptserver/test_geometry.py` |
| A6 session | `ptserver/session.py` (shot history, persistence, resume, error handling); merges A2's branch first; `tests/ptserver/test_session.py` |
| A7 viewer | `ptserver/viewer.py`, `ptserver/launch.py`, and of pooltool **only `pooltool/interact.py`** (where `pt.show` is defined); `tests/ptserver/test_viewer.py` |
| A8 frame export | `ptserver/frames.py`; `tests/ptserver/test_frames.py` |

**The `pt.show` hook (A7).** `pooltool/interact.py` keeps its API. Its `show()` hands
over to `ptserver.viewer.show(*args, **kwargs)` when the environment variable
`POOLTOOL_FRONTEND` is `unreal` (default `panda3d`: unchanged behaviour). A7 also makes
`interact.py` import `pooltool.ani.animate` lazily (inside `show`, and `Game` /
`ShotViewer` through a module `__getattr__`), which removes the Panda3D import that
`interact.py` adds to `import pooltool`. A1 makes `pooltool/__init__.py` take `Game`
lazily from there. The two meet at the integrator's merge; A1's test of "no Panda3D on
import" may mark the `interact.py` part as expected to fail until then.

---

## 7. Python functions the packages rely on

All in `ptserver`, importable without Unreal and without a window.

**`ptserver.protocol`** (A2): `PROTOCOL_VERSION`, `HOST`, `PORT_LINE_PREFIX`,
`MAX_MESSAGE_BYTES`, the envelope keys (`TYPE`, `ID`, `RE`, `BINARY_FOLLOWS`, `MORE`),
`Mode`, `MsgType`, `ErrorCode`, `ProtocolError(code, message)` (raise in a handler to
answer with `error`), `RemoteError` (Unreal answered with `error`), `encode(msg) ->
str`, `decode(text) -> dict`, `make(type, **fields) -> dict`, `reply(request, type,
**fields) -> dict`, `error(code, message, re=None) -> dict`, `require(msg, name,
kind)`, `optional(msg, name, kind, default)`.

**`ptserver.server`** (A2)

```python
Server(mode="game", *, port=0, warmup=None, once=False, install=True)
    .register(message_type, handler, *, replace=False)   # handler: async (Connection, Message) -> None
    .welcome_fields: list[Callable[[Connection], Mapping]]  # extra welcome fields
    .state: dict          # server-wide state for handlers (game, session)
    .mode, .port, .url, .ready, .connections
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
main(argv=None) -> int        # python -m ptserver
```

Every handler module has `install(server: Server) -> None`, which registers its
handlers and welcome fields; the module is already listed in `INSTALLERS`, so no
package edits `server.py` to plug in. Handlers run on the event loop: heavy work
(`simulate`, encoding a break) goes through `await asyncio.to_thread(...)`. A handler
module imports pooltool at its top, never lazily inside a handler: pooltool's circular
imports fail when two threads import it at once (seen in A0's first live start).

**`ptserver.game`** (A2): `install(server)`, `warm_up()`. A2 keeps the running game in
`server.state["game"]` and the played shots (`System` objects, in order) in
`server.state["shots"]`; A6 takes these over into `session.py`.

**`ptserver.trajectory`** (A3): `encode_shot(system, dt=DEFAULT_DT) -> bytes`,
`decode_shot(data) -> Trajectory` (`.version`, `.dt`, `.balls: dict[str, BallTrack]`
with `.id`, `.flags`, `.samples` of shape `(n, 8)` float32), `shot_header(system,
dt=DEFAULT_DT, index=0) -> dict`, `events_json(system) -> list[dict]`,
`ball_samples(ball, dt)`, `encode_tracks(tracks, dt, flags=None)`,
`integrate_rotation(w, t)`, `BallFlag`, `DEFAULT_DT` (0.01 s).

**`ptserver.geometry`** (A5): `table_geometry(table) -> dict` (a `TableGeometry`),
`table_box(table) -> pooltool.ani.table_box.TableBox` (without Panda3D; A3 uses it for
the off-table tails), `camera_json(camera_state | None) -> dict | None`.

**`ptserver.session`** (A6): `install(server)`.

**`ptserver.viewer`** (A7): `show(shot_or_shots, title="", camera_state=None, *,
parallel=False) -> None`, `install(server)`.

**`ptserver.launch`** (A7): `unreal_command(server_url, mode, *, executable=None,
project=None, extra_args=()) -> list[str]`, `launch_unreal(...same...) -> Popen`.
Unreal is found through `executable`, else `POOLTOOL_UNREAL_EXE`; an editor build
also needs `project` or `POOLTOOL_UNREAL_PROJECT`.

**`ptserver.frames`** (A8): `encode_image(pixels, index) -> bytes`,
`decode_image(data) -> (index, pixels (h, w, c))`, `render(system, size=(230, 144),
fps=30.0, camera_state=None, gray=False) -> NDArray[uint8]` (the counterpart of
`pooltool.ani.image.image_stack`; files are written by pooltool's existing
`ani/image/io.py`), `install(server)`.

---

## 8. Skeleton status (A0)

Working: transport, port line, envelope, dispatch in order, errors, `hello` /
`welcome` / `ready`, requests from Python with answers in parts, the trajectory frame
from `continuize` with real rotations (no pocket drops yet), the image frame codec,
the Unreal command line. Stubs: game handlers (A2), `table_box` is an estimate and
`camera_json` handles only `None` (A5), session (A6), `viewer.show` (A7),
`frames.render` (A8).
