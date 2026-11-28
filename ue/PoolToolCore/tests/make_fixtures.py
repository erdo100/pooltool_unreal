"""Write the test fixtures of PoolToolCoreTests with pooltool and ptserver.

Usage, from the repository root (``build_tests.cmd`` does this)::

    set PYTHONPATH=<repository root>
    python ue/PoolToolCore/tests/make_fixtures.py <output directory>

For each shot it writes ``<name>.pttr``, the trajectory frame exactly as ptserver
encodes it, and ``<name>.expected.txt``, what the C++ side must read from it and show
at chosen times. The expected poses are computed here independently of the C++ code:
interpolation through the relative rotation's axis and angle (not the slerp weights),
and the conversion to Unreal through rotation matrices (M R M with the x/y mirror M),
not through the quaternion formula of CONTRACT.md 4.4. The contract's formula is
checked against the matrices here as well.

Text format, one record per line, numbers as Python ``repr`` (they read back exactly)::

    frame <bytes> <dt> <ball count> <t_end>
    ball <index> <id as hex of its UTF-8 bytes> <flags> <sample count>
    sample <ball> <index> <t> <x> <y> <z> <qw> <qx> <qy> <qz>
    pose <ball> <time> <visible 0/1> <X cm> <Y cm> <Z cm> <qX> <qY> <qZ> <qW>

``pose`` is in Unreal's units and axes, the rotation as FQuat members (sign: W >= 0).
The image fixtures are ``image_rgb.ptim`` and ``image_gray.ptim`` (ptserver's
``encode_image``) and ``image.expected.txt`` with the RGB pixels and pooltool's gray
conversion of them (``rgb2gray``).

``messages.txt`` holds protocol messages (once for the smoke test of A4's drafts; the
Unreal module tests the protocol with ue/fixtures/protocol/messages.txt), one per line as ``<kind> <JSON text>``: ``welcome`` and
``error`` as a running ptserver sends them, the shot headers, events and table
geometry from ptserver's own functions, and every other message built after
CONTRACT.md 3.3 with ``ptserver.protocol.make``.
"""

from __future__ import annotations

import random
import sys
from pathlib import Path
from typing import Any

import numpy as np
from numpy.typing import NDArray
from websockets.sync.client import connect

import pooltool as pt
import pooltool.constants as const
from ptserver import protocol as P
from ptserver.frames import encode_image
from ptserver.geometry import table_geometry
from ptserver.server import serve_in_background
from ptserver.trajectory import (
    BallFlag,
    decode_shot,
    encode_shot,
    encode_tracks,
    shot_header,
)

REPO = Path(__file__).resolve().parents[3]
MIRROR = np.array([[0.0, 1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 0.0, 1.0]])
"""pooltool's axes to Unreal's: x and y swap (CONTRACT.md 4.4)."""
CM_PER_M = 100.0

Quat = NDArray[np.float64]


def qmul(a: Quat, b: Quat) -> Quat:
    """Hamilton product of (w, x, y, z) quaternions"""
    aw, ax, ay, az = a
    bw, bx, by, bz = b
    return np.array(
        [
            aw * bw - ax * bx - ay * by - az * bz,
            aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
        ]
    )


def qconj(q: Quat) -> Quat:
    return np.array([q[0], -q[1], -q[2], -q[3]])


def slerp(a: Quat, b: Quat, alpha: float) -> Quat:
    """Shortest-arc interpolation as a * (a^-1 b)^alpha, via axis and angle"""
    a = a / np.linalg.norm(a)
    b = b / np.linalg.norm(b)
    rel = qmul(qconj(a), b)
    if rel[0] < 0:
        rel = -rel
    sin_half = float(np.linalg.norm(rel[1:]))
    if sin_half == 0.0:
        return a
    angle = 2.0 * np.arctan2(sin_half, rel[0])
    axis = rel[1:] / sin_half
    half = 0.5 * alpha * angle
    step = np.concatenate([[np.cos(half)], np.sin(half) * axis])
    out = qmul(a, step)
    return out / np.linalg.norm(out)


def matrix(q: Quat) -> NDArray[np.float64]:
    """Rotation matrix of a unit (w, x, y, z) quaternion"""
    w, x, y, z = q
    return np.array(
        [
            [1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
            [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
            [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)],
        ]
    )


def quaternion(m: NDArray[np.float64]) -> Quat:
    """Unit (w, x, y, z) quaternion of a rotation matrix (Shepperd), with w >= 0"""
    trace = m[0, 0] + m[1, 1] + m[2, 2]
    if trace > 0:
        s = 2.0 * np.sqrt(1.0 + trace)
        q = [
            0.25 * s,
            (m[2, 1] - m[1, 2]) / s,
            (m[0, 2] - m[2, 0]) / s,
            (m[1, 0] - m[0, 1]) / s,
        ]
    elif m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = 2.0 * np.sqrt(1.0 + m[0, 0] - m[1, 1] - m[2, 2])
        q = [
            (m[2, 1] - m[1, 2]) / s,
            0.25 * s,
            (m[0, 1] + m[1, 0]) / s,
            (m[0, 2] + m[2, 0]) / s,
        ]
    elif m[1, 1] > m[2, 2]:
        s = 2.0 * np.sqrt(1.0 + m[1, 1] - m[0, 0] - m[2, 2])
        q = [
            (m[0, 2] - m[2, 0]) / s,
            (m[0, 1] + m[1, 0]) / s,
            0.25 * s,
            (m[1, 2] + m[2, 1]) / s,
        ]
    else:
        s = 2.0 * np.sqrt(1.0 + m[2, 2] - m[0, 0] - m[1, 1])
        q = [
            (m[1, 0] - m[0, 1]) / s,
            (m[0, 2] + m[2, 0]) / s,
            (m[1, 2] + m[2, 1]) / s,
            0.25 * s,
        ]
    out = np.array(q)
    out /= np.linalg.norm(out)
    return -out if out[0] < 0 else out


def to_unreal(position: NDArray[np.float64], rotation: Quat) -> list[float]:
    """Unreal location (cm) and FQuat (X, Y, Z, W) through matrices"""
    location = CM_PER_M * (MIRROR @ position)
    w, x, y, z = quaternion(MIRROR @ matrix(rotation) @ MIRROR)
    contract = np.array([-rotation[2], -rotation[1], -rotation[3], rotation[0]])
    contract = contract / np.linalg.norm(contract)
    if contract[3] < 0:
        contract = -contract
    if not np.allclose(contract, [x, y, z, w], atol=1e-9):
        raise AssertionError(f"CONTRACT.md 4.4 disagrees with the matrices: {rotation}")
    return [*map(float, location), float(x), float(y), float(z), float(w)]


def pose(samples: NDArray[np.float32], flags: int, t: float) -> list[float]:
    """CONTRACT.md 4.3 at time t: [visible, X, Y, Z, qX, qY, qZ, qW]"""
    data = samples.astype(np.float64)
    ts = data[:, 0]
    if not t > ts[0]:
        i = j = 0
        alpha = 0.0
    elif t >= ts[-1]:
        i = j = len(ts) - 1
        alpha = 0.0
    else:
        j = int(np.searchsorted(ts, t, side="right"))
        i = j - 1
        alpha = (t - ts[i]) / (ts[j] - ts[i])
    position = data[i, 1:4] + alpha * (data[j, 1:4] - data[i, 1:4])
    rotation = slerp(data[i, 4:8], data[j, 4:8], alpha)
    hidden = t > ts[-1] and flags & (BallFlag.POCKETED | BallFlag.LEFT_TABLE)
    return [0.0 if hidden else 1.0, *to_unreal(position, rotation)]


def times_for(samples: NDArray[np.float32], t_end: float, rng: np.random.Generator):
    """Times to check one ball at: its ends, sample times, midpoints, random times"""
    ts = samples[:, 0].astype(np.float64)
    picks = [-0.25, 0.0, float(ts[0]), float(ts[-1]), float(ts[-1]) + 1e-3]
    picks += [t_end, t_end + 0.5, 0.5 * t_end + 1.23e-3]
    if len(ts) > 2:
        k = len(ts) // 2
        picks += [float(ts[1]), float(ts[k]), 0.5 * float(ts[k] + ts[k + 1])]
        picks += [float(ts[k]) + 0.25 * float(ts[k + 1] - ts[k])]
    picks += [float(x) for x in rng.uniform(-0.1, t_end + 0.1, size=12)]
    return picks


def write_shot(out: Path, name: str, data: bytes) -> None:
    (out / f"{name}.pttr").write_bytes(data)
    shot = decode_shot(data)
    t_end = max(float(b.samples[-1, 0]) for b in shot.balls.values())
    rng = np.random.default_rng(20261128)
    lines = [f"frame {len(data)} {float(shot.dt)!r} {len(shot.balls)} {t_end!r}"]
    for index, (ball_id, track) in enumerate(shot.balls.items()):
        count = len(track.samples)
        lines.append(
            f"ball {index} {ball_id.encode('utf-8').hex()} {track.flags} {count}"
        )
        for k in sorted({0, 1 % count, count // 2, count - 1}):
            values = " ".join(repr(float(v)) for v in track.samples[k])
            lines.append(f"sample {index} {k} {values}")
        for t in times_for(track.samples, t_end, rng):
            values = " ".join(repr(v) for v in pose(track.samples, track.flags, t))
            lines.append(f"pose {index} {t!r} {values}")
    (out / f"{name}.expected.txt").write_text("\n".join(lines) + "\n", "utf-8")


def nineball_break() -> pt.System:
    table = pt.Table.from_game_type(pt.GameType.NINEBALL)
    # get_rack jitters the balls with the global generators and picks ids from a set;
    # with these seeds and PYTHONHASHSEED=0 (build_tests.cmd) the break is the same on
    # every run.
    random.seed(2026)
    np.random.seed(2026)
    balls = pt.get_rack(pt.GameType.NINEBALL, table)
    system = pt.System(table=table, balls=balls, cue=pt.Cue(cue_ball_id="cue"))
    system.strike(V0=8.0, phi=pt.aim.at_ball(system, "1"), b=0.1)
    return pt.simulate(system)


def uneven(example: bytes) -> bytes:
    """Balls with different sample counts, equal end times, UTF-8 and 32-byte ids"""
    source = decode_shot(example)
    full = next(iter(source.balls.values())).samples
    sparse = np.concatenate([full[::7], full[-1:]])
    if sparse[-2, 0] == sparse[-1, 0]:
        sparse = sparse[:-1]
    sparse = np.concatenate([sparse, sparse[-1:]])  # two equal times at the end
    still = np.zeros((2, 8), dtype=np.float32)
    still[:, 1:4] = [0.5, 1.0, 0.028575]
    still[:, 4] = 1.0
    still[1, 0] = 0.75
    tracks = {
        "full": full,
        "sparse ü": sparse,
        "abcdefghijklmnopqrstuvwxyz012345": still,
    }
    flags = {"full": BallFlag.POCKETED, "sparse ü": BallFlag.LEFT_TABLE}
    return encode_tracks(tracks, 0.01, flags)


def write_images(out: Path) -> None:
    try:
        from pooltool.ani.image.utils import rgb2gray
    except ImportError:  # pooltool's own rgb2gray is Pillow's "L" conversion
        from PIL import Image

        def rgb2gray(rgb: NDArray[np.uint8]) -> NDArray[np.uint8]:
            return np.array(Image.fromarray(rgb).convert(mode="L"))

    rgb = np.random.default_rng(7).integers(0, 256, size=(5, 7, 3), dtype=np.uint8)
    gray = rgb2gray(rgb)
    (out / "image_rgb.ptim").write_bytes(encode_image(rgb, 42))
    (out / "image_gray.ptim").write_bytes(encode_image(gray, 43))
    lines = [
        f"image {rgb.shape[1]} {rgb.shape[0]} 42 43",
        f"rgb {rgb.tobytes().hex()}",
        f"gray {gray.tobytes().hex()}",
    ]
    (out / "image.expected.txt").write_text("\n".join(lines) + "\n", "utf-8")


def server_messages() -> list[tuple[str, str]]:
    """``welcome`` and ``error`` exactly as a running server sends them"""
    with (
        serve_in_background(P.Mode.GAME, warmup=lambda: None) as bg,
        connect(bg.url) as ws,
    ):
        hello = P.make(P.MsgType.HELLO, id=1, protocol=1, mode=P.Mode.GAME)
        ws.send(P.encode(hello))
        welcome = ws.recv(timeout=10)
        ws.send(P.encode({"type": "no_such_message", "id": 2}))
        error = ws.recv(timeout=10)
    assert isinstance(welcome, str) and isinstance(error, str)
    return [("welcome", welcome), ("error", error)]


def shot_with_table(system: pt.System) -> dict[str, Any]:
    """A shot header as ``show`` and ``render_frames`` carry it"""
    balls = [
        {
            "id": ball.id,
            "radius": float(ball.params.R),
            "ball_set": ball.ballset.name if ball.ballset is not None else None,
        }
        for ball in system.balls.values()
    ]
    header = shot_header(system, index=0)
    return {**header, "table": table_geometry(system.table), "balls": balls}


def state_json(system: pt.System) -> dict[str, Any]:
    """A ``state`` after CONTRACT.md 3.3 with this system's table and balls"""
    balls = [
        {
            "id": ball.id,
            "pos": [float(x) for x in ball.state.rvw[0]],
            "motion": int(ball.state.s),
            "on_table": int(ball.state.s) != const.pocketed,
            "radius": float(ball.params.R),
            "ball_set": ball.ballset.name if ball.ballset is not None else None,
        }
        for ball in system.balls.values()
    ]
    return {
        "game_type": "NINEBALL",
        "table_name": "SEVEN_FOOT_SHOWOOD",
        "table": table_geometry(system.table),
        "ball_set": "pooltool_pocket",
        "ball_radius": 0.028575,
        "settings": {
            "enforce_rules": False,
            "three_dimensional": False,
            "cue_collision": True,
        },
        "players": [{"name": "Player 1"}, {"name": "Player 2"}],
        "active_player": 1,
        "scores": {"Player 1": 0, "Player 2": 1.5},
        "shot_number": 3,
        "inning": 2,
        "balls": balls,
        "cue_ball": "cue",
        "ball_in_hand": "ANYWHERE",
        "movable": ["cue"],
        "cueable": None,
        "legal_targets": ["1"],
        "call_shot": False,
        "ball_call": None,
        "pocket_call": None,
        "game_over": False,
        "winner": None,
        "log": ["Player 2 is up"],
    }


def write_messages(out: Path, system: pt.System) -> None:
    """Protocol messages for the drafts' smoke test, one per line"""
    cue = {"V0": 2.0, "phi": 95.5, "theta": 0.0, "a": 0.1, "b": -0.2}
    result = {
        "player": "Player 1",
        "legal": False,
        "reason": "cue ball scratched",
        "turn_over": True,
        "game_over": False,
        "winner": None,
        "score": {"Player 1": 0, "Player 2": 1},
        "potted": ["cue", "1"],
        "next_player": 1,
    }
    camera = {"position": [0.5, -1.0, 1.5], "look_at": [0.5, 1.0, 0.0], "fov": 40.0}
    make = P.make
    messages = [
        *server_messages(),
        ("ready", make(P.MsgType.READY)),
        (
            "shot",
            make(
                P.MsgType.SHOT,
                re=5,
                binary_follows=1,
                **shot_header(system, index=0),
                cue={**cue, "cue_ball": "cue"},
                result=result,
                replay=False,
            ),
        ),
        (
            "show",
            make(
                P.MsgType.SHOW,
                id=1,
                binary_follows=1,
                title="example",
                camera=None,
                parallel=False,
                shots=[shot_with_table(system)],
            ),
        ),
        (
            "render_frames",
            make(
                P.MsgType.RENDER_FRAMES,
                id=2,
                binary_follows=1,
                shot=shot_with_table(system),
                width=230,
                height=144,
                fps=30.0,
                camera=camera,
                gray=True,
            ),
        ),
        ("state", make(P.MsgType.STATE, re=3, **state_json(system))),
        (
            "place_cue_ball_ack",
            make(P.MsgType.ACK, re=4, ok=True, reason="", pos=[0.5, 0.3, 0.028575]),
        ),
        ("call_shot_ack", make(P.MsgType.ACK, re=6, ok=False, reason="no pocket")),
        ("ack", make(P.MsgType.ACK, re=1)),
        (
            "hello",
            make(P.MsgType.HELLO, id=1, protocol=1, mode="game", client="pytest"),
        ),
        (
            "new_game",
            make(
                P.MsgType.NEW_GAME,
                id=2,
                game_type="THREECUSHION",
                table=None,
                players=[{"name": "A"}, {"name": "B"}],
                enforce_rules=True,
            ),
        ),
        (
            "place_cue_ball",
            make(P.MsgType.PLACE_CUE_BALL, id=3, ball=None, pos=[0.5, 0.3]),
        ),
        ("call_shot", make(P.MsgType.CALL_SHOT, id=4, ball="9", pocket="rc")),
        ("shoot", make(P.MsgType.SHOOT, id=5, **cue, cue_ball=None)),
        ("replay", make(P.MsgType.REPLAY, id=6, shot_index=0)),
        ("frames", make(P.MsgType.FRAMES, re=2, count=2, binary_follows=2, more=True)),
    ]
    lines = [
        f"{kind} {text if isinstance(text, str) else P.encode(text)}"
        for kind, text in messages
    ]
    (out / "messages.txt").write_text("\n".join(lines) + "\n", "utf-8")


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print("usage: make_fixtures.py <output directory>", file=sys.stderr)
        return 2
    here = Path(pt.__file__).resolve()
    if REPO not in here.parents:
        print(
            f"pooltool comes from {here}, not from {REPO}; "
            "run from the repository root with PYTHONPATH set to it",
            file=sys.stderr,
        )
        return 1
    out = Path(argv[1])
    out.mkdir(parents=True, exist_ok=True)
    example_system = pt.simulate(pt.System.example())
    example = encode_shot(example_system)
    write_shot(out, "example", example)
    write_shot(out, "nineball_break", encode_shot(nineball_break()))
    write_shot(out, "uneven", uneven(example))
    write_images(out)
    write_messages(out, example_system)
    print(f"fixtures written to {out} (pooltool {pt.__version__} from {here.parent})")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
