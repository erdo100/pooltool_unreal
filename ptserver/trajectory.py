"""Binary trajectory frames: every ball's samples of one shot.

Owner: package A3. The format is fixed in ``ue_port/CONTRACT.md`` ("Binary trajectory
frame"); this module is its reference implementation, and Unreal's reader (A4, C2)
must decode exactly what :func:`encode_shot` writes.

Little-endian throughout::

    header   16 bytes   magic "PTTR", uint16 version (1), uint16 ball count N,
                        float32 dt (s), uint32 reserved (0)
    balls    N x 40     char[32] id (UTF-8, zero-padded), uint32 sample count,
                        uint32 flags (see BallFlag)
    samples  per ball, in table order: count x 8 float32
                        t (s), x, y, z (m), qw, qx, qy, qz

Positions and rotations are pooltool-native: metres, pooltool's right-handed axes,
z up. The rotation is a unit quaternion relative to the ball's orientation at the
first sample, which is the identity.

Where the samples come from (package A3):

* A ball's motion is :func:`pooltool.evolution.continuous.continuize_ball`, one state
  every ``dt`` from the strike to the end of the shot.
* The rotation is the integration of the ball's angular velocity that pooltool's
  renderer does (:func:`pooltool.ani.utils.as_quaternion`, which imports Panda3D and so
  is repeated here as :func:`integrate_rotation`).
* A ball that leaves the table gets the tail of :mod:`pooltool.ani.off_table`
  (numpy and numba only), the same one the Panda3D renderer plays: the exit state and
  one second of flight, rail bounces and floor skids, sampled every ``dt``. The table
  box it bounces on comes from :func:`ptserver.geometry.table_box`.
* A pocketed ball gets a drop (:func:`pocket_drop`): pooltool's simulation puts it on
  the pocket floor at the instant of the pocket event, so the continuized history
  teleports it. For display the ball instead falls from its rim state to the floor.
  Like the off-table tail this is render-only and feeds back into nothing.

The tails are plain extra samples of the ball, so a player treats them like any other
motion. They can run past ``System.t``, and the time between a ball's last two samples
is not ``dt``.

Run ``python -m ptserver.trajectory fixtures`` to rebuild ``ue/fixtures/`` and
``python -m ptserver.trajectory bench`` to time the encoder.
"""

from __future__ import annotations

import argparse
import json
import struct
from collections.abc import Mapping, Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np
from numba import jit
from numpy.typing import NDArray

import pooltool.ani.off_table as off_table
import pooltool.constants as const
from pooltool.ani.table_box import TableBox
from pooltool.events.datatypes import EventType
from pooltool.evolution.continuous import continuize_ball
from pooltool.objects.ball.datatypes import Ball, BallHistory
from pooltool.system.datatypes import System
from ptserver.geometry import table_box as geometry_table_box

MAGIC = b"PTTR"
FORMAT_VERSION = 1
DEFAULT_DT = 0.01
"""Seconds between samples; pooltool's own continuize default."""
FLOATS_PER_SAMPLE = 8
ID_BYTES = 32

HEADER = struct.Struct("<4sHHfI")
BALL_ENTRY = struct.Struct(f"<{ID_BYTES}sII")


class BallFlag:
    """Bits of a ball entry's ``flags``"""

    POCKETED = 1
    """The ball ends the shot in a pocket."""
    LEFT_TABLE = 2
    """The ball leaves the table during the shot."""
    ABSENT = 4
    """The ball is not on the table when the shot starts (pocketed or off the table
    before it): hidden for the whole shot (wave D, asked for by C2)."""


@dataclass(frozen=True)
class BallTrack:
    """One ball's samples, as decoded"""

    id: str
    flags: int
    samples: NDArray[np.float32]
    """Shape ``(count, 8)``: t, x, y, z, qw, qx, qy, qz."""


@dataclass(frozen=True)
class Trajectory:
    """A decoded trajectory frame"""

    version: int
    dt: float
    balls: dict[str, BallTrack]


def encode_shot(
    system: System, dt: float = DEFAULT_DT, box: TableBox | None = None
) -> bytes:
    """Encode a simulated shot as one binary trajectory frame

    Args:
        system: A simulated system. It is not modified.
        dt: Seconds between samples.
        box: The table box that balls leaving the table bounce on; by default
            :func:`ptserver.geometry.table_box` of the system's table, which is only
            asked for when a ball does leave the table.

    Raises:
        ValueError: the system was not simulated, or a ball id is longer than 32
            bytes in UTF-8.
    """
    tracks, flags = shot_tracks(system, dt, box)
    return encode_tracks(tracks, dt, flags)


def shot_tracks(
    system: System, dt: float = DEFAULT_DT, box: TableBox | None = None
) -> tuple[dict[str, NDArray[np.float32]], dict[str, int]]:
    """Every ball's samples (with pocket drops and off-table tails) and flags

    This is what :func:`encode_shot` writes; see there for the arguments.
    """
    if not system.simulated:
        raise ValueError("only a simulated system has trajectories to encode")
    tracks: dict[str, NDArray[np.float32]] = {}
    flags: dict[str, int] = {}
    for ball_id in system.balls:
        if box is None and off_table.crossing_event(system, ball_id) is not None:
            box = geometry_table_box(system.table)
        tracks[ball_id], flags[ball_id] = ball_track(system, ball_id, dt, box)
    return tracks, flags


def ball_track(
    system: System, ball_id: str, dt: float = DEFAULT_DT, box: TableBox | None = None
) -> tuple[NDArray[np.float32], int]:
    """One ball's samples ``(count, 8)`` and its :class:`BallFlag` bits

    ``box`` is needed only if the ball leaves the table.
    """
    ball = system.balls[ball_id]
    history = continuize_ball(ball, dt)
    flags = 0
    start = ball.history[0].s if len(ball.history) else ball.state.s
    if start in (const.pocketed, const.off_table):
        flags |= BallFlag.ABSENT

    crossing = off_table.crossing_event(system, ball_id)
    if crossing is not None:
        if box is None:
            raise ValueError(f"ball {ball_id!r} leaves the table, so a box is needed")
        history = off_table.with_tail(
            history, off_table.exit_state(crossing), ball.params, box, dt
        )
        flags |= BallFlag.LEFT_TABLE
    elif ball.state.s == const.pocketed:
        history = pocket_drop(system, ball_id, history, dt)
        flags |= BallFlag.POCKETED

    rvws, _, ts = history.vectorize()
    return _samples(rvws, ts), flags


def ball_samples(ball: Ball, dt: float = DEFAULT_DT) -> NDArray[np.float32]:
    """A ball's plain samples every ``dt`` seconds, shape ``(count, 8)``

    Without pocket drops or off-table tails, which need the system's events
    (:func:`ball_track` has them).
    """
    rvws, _, ts = continuize_ball(ball, dt).vectorize()
    return _samples(rvws, ts)


def _samples(rvws: NDArray[np.float64], ts: NDArray[np.float64]) -> NDArray[np.float32]:
    samples = np.empty((len(ts), FLOATS_PER_SAMPLE), dtype=np.float32)
    samples[:, 0] = ts
    samples[:, 1:4] = rvws[:, 0, :]
    samples[:, 4:8] = integrate_rotation(rvws[:, 2, :], ts)
    return samples


def pocket_drop(
    system: System, ball_id: str, history: BallHistory, dt: float
) -> BallHistory:
    """Replace a pocketed ball's teleport by a fall into the pocket

    pooltool's pocket event sets the ball down on the pocket floor at once, so in a
    continuized history the ball jumps from the pocket's rim to its floor within one
    ``dt``. Here the states from the event on are replaced by the state at the event
    (the ball as it reaches the pocket) and a fall: ``z`` follows free fall from there
    to the pocket floor, ``x`` and ``y`` ease (smoothstep) from the rim to the pocket
    centre over the same time, and the ball keeps its spin until it lands. The last
    state is the pocketed state pooltool ends with. Samples are every ``dt`` after the
    event, plus the landing (``sqrt(2 h / g)`` after the event, about 0.15 s). If the
    event cannot be found the history is returned unchanged.
    """
    event = next(
        (
            ev
            for ev in system.events
            if ev.event_type == EventType.BALL_POCKET and ev.agents[0].id == ball_id
        ),
        None,
    )
    k = int(np.argmax(history.ss == const.pocketed))
    if event is None or history.ss[k] != const.pocketed:
        return history
    entering = event.agents[0].initial
    assert isinstance(entering, Ball)
    g = entering.params.g

    start = entering.state.rvw
    end = history.rvws[-1]
    height = float(start[0, 2] - end[0, 2])
    fall = float(np.sqrt(2.0 * max(height, 0.0) / g))
    n = max(int(np.ceil(fall / dt - 1e-9)), 1)
    taus = np.arange(1, n + 1) * dt
    taus[-1] = fall
    u = taus / fall if fall > 0 else np.ones(n)
    ease = u * u * (3.0 - 2.0 * u)

    rvws = np.zeros((n, 3, 3))
    rvws[:, 0, :2] = start[0, :2] + ease[:, None] * (end[0, :2] - start[0, :2])
    rvws[:, 0, 2] = start[0, 2] - 0.5 * g * taus**2
    rvws[:, 1, 2] = -g * taus
    rvws[:, 2, :] = start[2]
    rvws[-1] = end

    return BallHistory.from_vectorization(
        (
            np.concatenate([history.rvws[:k], start[None], rvws]),
            np.concatenate([history.ss[:k], np.full(n + 1, const.airborne)]),
            np.concatenate([history.ts[:k], [event.time], event.time + taus]),
        )
    )


def encode_tracks(
    tracks: Mapping[str, NDArray[Any]],
    dt: float,
    flags: Mapping[str, int] | None = None,
) -> bytes:
    """Encode per-ball sample arrays (each ``(count, 8)``) as a trajectory frame"""
    if len(tracks) > 0xFFFF:
        raise ValueError(f"at most 65535 balls, got {len(tracks)}")
    flags = {} if flags is None else flags
    parts = [HEADER.pack(MAGIC, FORMAT_VERSION, len(tracks), dt, 0)]
    blocks: list[bytes] = []
    for ball_id, samples in tracks.items():
        encoded_id = ball_id.encode("utf-8")
        if len(encoded_id) > ID_BYTES:
            raise ValueError(f"ball id {ball_id!r} is longer than {ID_BYTES} bytes")
        block = np.ascontiguousarray(samples, dtype="<f4")
        if block.ndim != 2 or block.shape[1] != FLOATS_PER_SAMPLE:
            raise ValueError(
                f"samples of {ball_id!r} must have shape (count, 8), got {block.shape}"
            )
        parts.append(BALL_ENTRY.pack(encoded_id, len(block), flags.get(ball_id, 0)))
        blocks.append(block.tobytes())
    return b"".join(parts + blocks)


def decode_shot(data: bytes) -> Trajectory:
    """Decode a trajectory frame (the inverse of :func:`encode_shot`)

    Raises:
        ValueError: wrong magic, unknown version, or a size that does not add up.
    """
    if len(data) < HEADER.size:
        raise ValueError(f"trajectory frame of {len(data)} bytes has no header")
    magic, version, count, dt, _ = HEADER.unpack_from(data, 0)
    if magic != MAGIC:
        raise ValueError(f"not a trajectory frame: magic {magic!r}")
    if version != FORMAT_VERSION:
        raise ValueError(f"trajectory format version {version} is not supported")
    offset = HEADER.size
    entries: list[tuple[str, int, int]] = []
    for _ in range(count):
        if offset + BALL_ENTRY.size > len(data):
            raise ValueError("trajectory frame ends inside the ball table")
        raw_id, samples, flags = BALL_ENTRY.unpack_from(data, offset)
        entries.append((raw_id.rstrip(b"\0").decode("utf-8"), samples, flags))
        offset += BALL_ENTRY.size
    balls: dict[str, BallTrack] = {}
    for ball_id, samples, flags in entries:
        size = samples * FLOATS_PER_SAMPLE * 4
        if offset + size > len(data):
            raise ValueError(f"trajectory frame ends inside the samples of {ball_id!r}")
        block = np.frombuffer(data, dtype="<f4", count=samples * 8, offset=offset)
        balls[ball_id] = BallTrack(
            ball_id, flags, block.reshape(samples, FLOATS_PER_SAMPLE).copy()
        )
        offset += size
    if offset != len(data):
        raise ValueError(f"{len(data) - offset} bytes after the last sample")
    return Trajectory(version, float(dt), balls)


def events_json(system: System) -> list[dict[str, Any]]:
    """The shot's events as protocol objects: time, type and agents"""
    return [
        {
            "time": float(event.time),
            "type": str(event.event_type),
            "agents": [
                {"id": agent.id, "type": str(agent.agent_type)}
                for agent in event.agents
            ],
        }
        for event in system.events
    ]


def shot_header(
    system: System, dt: float = DEFAULT_DT, index: int = 0
) -> dict[str, Any]:
    """The JSON fields every shot header carries (``shot``, ``show``,
    ``render_frames``), without the envelope"""
    return {
        "index": index,
        "dt": dt,
        "duration": float(system.t),
        "events": events_json(system),
    }


@jit(nopython=True, cache=const.use_numba_cache)
def integrate_rotation(
    w: NDArray[np.float64], t: NDArray[np.float64]
) -> NDArray[np.float64]:
    """Integrate world-frame angular velocities into unit quaternions (w, x, y, z)

    The first row is the identity. Row ``i`` is row ``i - 1`` rotated by ``w[i]`` over
    ``t[i] - t[i - 1]``, applied in the world frame (``q_i = dq * q_{i-1}``). This is
    the integration pooltool's Panda3D renderer does (``ani.utils.as_quaternion``),
    repeated here because that module imports Panda3D.
    """
    num = len(t)
    quats = np.empty((num, 4))
    if num == 0:
        return quats
    quats[0, 0] = 1.0
    quats[0, 1:] = 0.0
    for i in range(1, num):
        wx, wy, wz = w[i, 0], w[i, 1], w[i, 2]
        norm = np.sqrt(wx * wx + wy * wy + wz * wz)
        if norm == 0.0:
            quats[i] = quats[i - 1]
            continue
        half = 0.5 * norm * (t[i] - t[i - 1])
        scale = np.sin(half) / norm
        dr, di, dj, dk = np.cos(half), wx * scale, wy * scale, wz * scale
        r, a, b, c = quats[i - 1, 0], quats[i - 1, 1], quats[i - 1, 2], quats[i - 1, 3]
        quats[i, 0] = dr * r - di * a - dj * b - dk * c
        quats[i, 1] = dr * a + di * r + dj * c - dk * b
        quats[i, 2] = dr * b - di * c + dj * r + dk * a
        quats[i, 3] = dr * c + di * b - dj * a + dk * r
        quats[i] /= np.sqrt((quats[i] ** 2).sum())
    return quats


def sample_track(
    samples: NDArray[Any], t: float, flags: int = 0
) -> tuple[NDArray[np.float64], NDArray[np.float64], bool]:
    """A ball's pose at time ``t`` as playback does it (CONTRACT 4.3)

    Positions are linear between neighbouring samples and rotations slerp (shortest
    path). Before the first sample the ball holds the first, after the last it holds the
    last and, with ``POCKETED`` or ``LEFT_TABLE`` in ``flags``, is hidden. With
    ``ABSENT`` it is hidden at every time.

    Returns:
        ``(position, quaternion (w, x, y, z), visible)``. The reference for the C++
        tests: this and the C++ sampler must agree.
    """
    ts = samples[:, 0].astype(np.float64)
    present = not flags & BallFlag.ABSENT
    if t <= ts[0]:
        return (
            samples[0, 1:4].astype(np.float64),
            samples[0, 4:8].astype(np.float64),
            present,
        )
    if t >= ts[-1]:
        # At the last time itself the last sample applies, even when an earlier one
        # has the same time (as in ue/PoolToolCore); hidden only after it
        hidden = t > ts[-1] and bool(flags & (BallFlag.POCKETED | BallFlag.LEFT_TABLE))
        return (
            samples[-1, 1:4].astype(np.float64),
            samples[-1, 4:8].astype(np.float64),
            present and not hidden,
        )
    i = int(np.searchsorted(ts, t, side="right")) - 1
    i = min(i, len(ts) - 2)
    span = ts[i + 1] - ts[i]
    f = 0.0 if span <= 0 else (t - ts[i]) / span
    pos = (1 - f) * samples[i, 1:4].astype(np.float64) + f * samples[i + 1, 1:4].astype(
        np.float64
    )
    quat = slerp(
        samples[i, 4:8].astype(np.float64), samples[i + 1, 4:8].astype(np.float64), f
    )
    return pos, quat, present


def slerp(
    q0: NDArray[np.float64], q1: NDArray[np.float64], f: float
) -> NDArray[np.float64]:
    """Spherical interpolation of unit quaternions along the shortest path"""
    dot = float(np.dot(q0, q1))
    if dot < 0.0:
        q1 = -q1
        dot = -dot
    if dot > 0.9995:
        q = (1 - f) * q0 + f * q1
    else:
        theta = np.arccos(dot)
        q = (np.sin((1 - f) * theta) * q0 + np.sin(f * theta) * q1) / np.sin(theta)
    return q / np.linalg.norm(q)


def to_unreal_position(p: Sequence[float] | NDArray[Any]) -> list[float]:
    """pooltool metres to Unreal centimetres (CONTRACT 4.4): X = 100 y, Y = 100 x"""
    return [100.0 * float(p[1]), 100.0 * float(p[0]), 100.0 * float(p[2])]


def to_unreal_quat(q: Sequence[float] | NDArray[Any]) -> list[float]:
    """pooltool ``(qw, qx, qy, qz)`` to Unreal's ``FQuat`` as ``[X, Y, Z, W]``"""
    return [-float(q[2]), -float(q[1]), -float(q[3]), float(q[0])]


# ---------------------------------------------------------------------------------
# Golden fixtures


FIXTURE_DIR = Path(__file__).resolve().parents[1] / "ue" / "fixtures"
FIXTURE_TOLERANCE = {"position_cm": 0.01, "rotation": 1e-4}
"""What a C++ test may differ by: centimetres per axis, and ``1 - |dot|`` of quaternions
(both sides are float32 from the same samples; the slack is float32 rounding)."""
EXPECTED_TIMES = (0.0, 0.004, 0.137, 0.5, 1.0, 1.7321, 2.5, 4.0)


@dataclass(frozen=True)
class FixtureSpec:
    """How a golden shot is made"""

    name: str
    description: str
    game_type: str
    table: str
    balls: dict[str, tuple[float, float]]
    """Ball id to ``(x, y)`` in units of the table width and length, ``(0..1, 0..1)``"""
    cue_ball: str
    shot: dict[str, float]
    """``V0``, ``phi`` (unless ``aim`` names a ball to cut toward), ``theta``, ``a``, ``b``"""
    aim: str | None = None
    is_3d: bool = False
    """Simulate with the 3D engine; only it lets a ball fly off the table"""


def fixture_specs() -> list[FixtureSpec]:
    """The golden shots. Changing one means regenerating the fixtures and the C++ side."""
    return [
        FixtureSpec(
            "threecushion_spin",
            "Three-cushion: white struck high-right with side spin, several cushions.",
            "THREECUSHION",
            "BILLIARD_WIP",
            {"white": (0.5, 0.25), "yellow": (0.62, 0.30), "red": (0.5, 0.75)},
            "white",
            {"V0": 3.0, "phi": 62.0, "theta": 0.0, "a": 0.35, "b": 0.2},
        ),
        FixtureSpec(
            "pool_pot",
            "Pool: the cue ball pots the 1 ball in the lower-left corner pocket.",
            "NINEBALL",
            "SEVEN_FOOT_SHOWOOD",
            {"cue": (0.6 / 0.9906, 0.6 / 1.9812), "1": (0.2 / 0.9906, 0.2 / 1.9812)},
            "cue",
            {"V0": 2.5, "theta": 0.0, "a": 0.0, "b": 0.0},
            aim="1",
        ),
        FixtureSpec(
            "snooker_pot",
            "Snooker: the white pots the pink in the top-left corner and follows it in.",
            "SNOOKER",
            "SNOOKER_GENERIC",
            {
                "white": (0.360, 0.8406),
                "pink": (0.1406, 0.9387),
                "red_01": (0.5, 0.45),
                "red_02": (0.52, 0.50),
                "black": (0.5, 0.2),
            },
            "white",
            {"V0": 2.0, "theta": 0.0, "a": 0.0, "b": 0.0},
            aim="pink",
        ),
        FixtureSpec(
            "sumtothree_draw",
            "Sum to three: a stun-draw shot with left spin.",
            "SUMTOTHREE",
            "SUMTOTHREE_WIP",
            {"cue": (0.5, 0.25), "object": (0.5, 0.75)},
            "cue",
            {"V0": 2.2, "phi": 88.0, "theta": 0.0, "a": -0.4, "b": -0.5},
        ),
        FixtureSpec(
            "pool_off_table",
            "Pool, 3D engine: a jump shot sends the cue ball flying over the rail.",
            "NINEBALL",
            "SEVEN_FOOT_SHOWOOD",
            {"cue": (0.5, 0.3), "1": (0.5, 0.7)},
            "cue",
            {"V0": 3.0, "phi": 0.0, "theta": 20.0, "a": 0.0, "b": 0.0},
            is_3d=True,
        ),
    ]


def build_fixture_system(spec: FixtureSpec) -> System:
    """The simulated system of a golden shot (deterministic)"""
    from pooltool.ai.aim import at_ball
    from pooltool.evolution.engine import SimulationEngine
    from pooltool.evolution.event_based.simulate import simulate
    from pooltool.game.datatypes import GameType
    from pooltool.layouts import get_rack
    from pooltool.objects.cue.datatypes import Cue
    from pooltool.objects.table.datatypes import Table
    from pooltool.physics.resolve.resolver import default_resolver_3d

    game_type = GameType[spec.game_type]
    table = Table.from_game_type(game_type)
    rack = get_rack(game_type, table)
    balls = {}
    for ball_id, (fx, fy) in spec.balls.items():
        ball = rack[ball_id]
        ball.state.rvw[0, :2] = (fx * table.w, fy * table.l)
        balls[ball_id] = ball
    cue = Cue.from_game_type(game_type)
    cue.cue_ball_id = spec.cue_ball
    system = System(cue=cue, table=table, balls=balls)
    shot = spec.shot
    phi = at_ball(system, spec.aim) if spec.aim is not None else shot["phi"]
    system.cue.set_state(
        V0=shot["V0"], phi=phi, theta=shot["theta"], a=shot["a"], b=shot["b"]
    )
    if spec.is_3d:
        engine = SimulationEngine(is_3d=True, resolver=default_resolver_3d())
        return simulate(system, engine=engine)
    return simulate(system)


def fixture_files(spec: FixtureSpec, dt: float = DEFAULT_DT) -> dict[str, bytes]:
    """The three files of a golden shot, by file name (``.pttr``, ``.json`` and
    ``.expected.json``)"""
    system = build_fixture_system(spec)
    tracks, flags = shot_tracks(system, dt)
    frame = encode_tracks(tracks, dt, flags)
    track = decode_shot(frame)  # expected values come from what the frame holds

    cue: dict[str, Any] = {key: float(value) for key, value in spec.shot.items()}
    cue["phi"] = float(system.cue.phi)
    cue["cue_ball"] = spec.cue_ball
    potted = [ball_id for ball_id, f in flags.items() if f & BallFlag.POCKETED]
    shot_message = {
        "type": "shot",
        "id": 1,
        "re": 1,
        "binary_follows": 1,
        **shot_header(system, dt),
        "cue": cue,
        "result": {
            "player": "Player 1",
            "legal": True,
            "reason": "",
            "turn_over": False,
            "game_over": False,
            "winner": None,
            "score": {"Player 1": 0},
            "potted": potted,
            "next_player": 0,
        },
        "replay": False,
        "fixture": {
            "name": spec.name,
            "description": spec.description,
            "game_type": spec.game_type,
            "table": spec.table,
            "ball_ids": list(track.balls),
            "flags": {ball_id: t.flags for ball_id, t in track.balls.items()},
            "sample_counts": {
                ball_id: len(t.samples) for ball_id, t in track.balls.items()
            },
            "frame_bytes": len(frame),
        },
    }

    t_end = float(max(t.samples[-1, 0] for t in track.balls.values()))
    times = sorted({*EXPECTED_TIMES, round(t_end, 4), round(t_end + 1.0, 4)})
    balls: dict[str, Any] = {}
    for ball_id, ball in track.balls.items():
        samples = ball.samples
        count = len(samples)
        indices = sorted(
            {0, min(1, count - 1), count // 4, count // 2, 3 * count // 4}
            | {max(count - 2, 0), count - 1}
        )
        balls[ball_id] = {
            "flags": ball.flags,
            "sample_count": count,
            "samples": [
                {
                    "index": i,
                    "t": float(samples[i, 0]),
                    "position": [float(v) for v in samples[i, 1:4]],
                    "quaternion": [float(v) for v in samples[i, 4:8]],
                }
                for i in indices
            ],
            "at_time": [_expected_at(samples, ball.flags, t) for t in times],
        }
    expected = {
        "name": spec.name,
        "dt": dt,
        "t_end": t_end,
        "tolerance": FIXTURE_TOLERANCE,
        "notes": (
            "samples: raw rows of the frame (pooltool metres, quaternion w x y z). "
            "at_time: playback per CONTRACT 4.3 (linear positions, shortest-path "
            "slerp, hold before the first and after the last sample, hidden after the "
            "last sample when flagged), then converted per CONTRACT 4.4 with the "
            "ball's start rotation as identity. Compare positions per axis in cm and "
            "rotations as 1 - |dot| of the quaternions (q and -q are the same "
            "rotation)."
        ),
        "balls": balls,
    }
    base = spec.name
    return {
        f"{base}.pttr": frame,
        f"{base}.json": _dump(shot_message),
        f"{base}.expected.json": _dump(expected),
    }


def _expected_at(samples: NDArray[np.float32], flags: int, t: float) -> dict[str, Any]:
    pos, quat, visible = sample_track(samples, t, flags)
    return {
        "t": t,
        "visible": visible,
        "pooltool": {
            "position": [float(v) for v in pos],
            "quaternion": [float(v) for v in quat],
        },
        "unreal": {
            "position_cm": to_unreal_position(pos),
            "quat_xyzw": to_unreal_quat(quat),
        },
    }


def _dump(obj: Any) -> bytes:
    return (json.dumps(obj, indent=1, ensure_ascii=False) + "\n").encode("utf-8")


def write_fixtures(out_dir: Path = FIXTURE_DIR, dt: float = DEFAULT_DT) -> list[Path]:
    """Rebuild the golden fixtures in ``out_dir``; returns the files written"""
    out_dir.mkdir(parents=True, exist_ok=True)
    written = []
    for spec in fixture_specs():
        for name, data in fixture_files(spec, dt).items():
            path = out_dir / name
            path.write_bytes(data)
            written.append(path)
    return written


def benchmark_systems() -> dict[str, System]:
    """A three-ball three-cushion shot and a 16-ball (eight ball) break, simulated"""
    from pooltool.evolution.event_based.simulate import simulate
    from pooltool.game.datatypes import GameType
    from pooltool.layouts import get_rack
    from pooltool.objects.cue.datatypes import Cue
    from pooltool.objects.table.datatypes import Table

    systems = {"three balls": build_fixture_system(fixture_specs()[0])}
    table = Table.from_game_type(GameType.EIGHTBALL)
    cue = Cue.from_game_type(GameType.EIGHTBALL)
    cue.cue_ball_id = "cue"
    cue.set_state(V0=8.0, phi=90.0, theta=0.0, a=0.0, b=0.0)
    systems["16-ball break"] = simulate(
        System(cue=cue, table=table, balls=get_rack(GameType.EIGHTBALL, table))
    )
    return systems


def benchmark(repeat: int = 20, dt: float = DEFAULT_DT) -> list[dict[str, Any]]:
    """Time :func:`encode_shot` (best and median of ``repeat`` runs) and size the frame"""
    import time

    rows = []
    for name, system in benchmark_systems().items():
        data = encode_shot(system, dt)  # first call compiles numba
        times = []
        for _ in range(repeat):
            start = time.perf_counter()
            encode_shot(system, dt)
            times.append(time.perf_counter() - start)
        times.sort()
        samples = sum(len(b.samples) for b in decode_shot(data).balls.values())
        rows.append(
            {
                "shot": name,
                "balls": len(system.balls),
                "duration_s": round(float(system.t), 2),
                "samples": samples,
                "bytes": len(data),
                "encode_best_ms": round(1e3 * times[0], 2),
                "encode_median_ms": round(1e3 * times[len(times) // 2], 2),
            }
        )
    return rows


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="python -m ptserver.trajectory",
        description="Trajectory frame tools.",
    )
    sub = parser.add_subparsers(dest="command", required=True)
    fixtures = sub.add_parser("fixtures", help="rebuild the golden fixtures")
    fixtures.add_argument("--out", type=Path, default=FIXTURE_DIR)
    sub.add_parser("bench", help="time encode_shot and size the frame")
    args = parser.parse_args(argv)
    if args.command == "fixtures":
        for path in write_fixtures(args.out):
            print(f"{path} ({path.stat().st_size} bytes)")
    elif args.command == "bench":
        for row in benchmark():
            print(json.dumps(row))
    return 0


__all__ = [
    "BALL_ENTRY",
    "DEFAULT_DT",
    "FIXTURE_DIR",
    "FLOATS_PER_SAMPLE",
    "FORMAT_VERSION",
    "HEADER",
    "ID_BYTES",
    "MAGIC",
    "BallFlag",
    "BallTrack",
    "FixtureSpec",
    "Trajectory",
    "ball_samples",
    "ball_track",
    "benchmark",
    "benchmark_systems",
    "build_fixture_system",
    "decode_shot",
    "encode_shot",
    "encode_tracks",
    "events_json",
    "fixture_files",
    "fixture_specs",
    "integrate_rotation",
    "main",
    "pocket_drop",
    "sample_track",
    "shot_header",
    "shot_tracks",
    "slerp",
    "to_unreal_position",
    "to_unreal_quat",
    "write_fixtures",
]


if __name__ == "__main__":
    raise SystemExit(main())
