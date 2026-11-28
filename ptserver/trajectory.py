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

Skeleton status (A0): samples come from :func:`pooltool.evolution.continuize_ball`, so
pocket drops and the tails of balls leaving the table are not in yet (A3 adds them).
"""

from __future__ import annotations

import struct
from collections.abc import Mapping
from dataclasses import dataclass
from typing import Any

import numpy as np
from numba import jit
from numpy.typing import NDArray

import pooltool.constants as const
from pooltool.evolution.continuous import continuize_ball
from pooltool.objects.ball.datatypes import Ball
from pooltool.system.datatypes import System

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


def encode_shot(system: System, dt: float = DEFAULT_DT) -> bytes:
    """Encode a simulated shot as one binary trajectory frame

    Args:
        system: A simulated system. It is not modified.
        dt: Seconds between samples.

    Raises:
        ValueError: the system was not simulated, or a ball id is longer than 32
            bytes in UTF-8.
    """
    if not system.simulated:
        raise ValueError("only a simulated system has trajectories to encode")
    tracks: dict[str, NDArray[np.float32]] = {}
    flags: dict[str, int] = {}
    for ball_id, ball in system.balls.items():
        tracks[ball_id] = ball_samples(ball, dt)
        flags[ball_id] = BallFlag.POCKETED if ball.state.s == const.pocketed else 0
    return encode_tracks(tracks, dt, flags)


def ball_samples(ball: Ball, dt: float = DEFAULT_DT) -> NDArray[np.float32]:
    """A ball's samples every ``dt`` seconds, shape ``(count, 8)``"""
    rvws, _, ts = continuize_ball(ball, dt).vectorize()
    samples = np.empty((len(ts), FLOATS_PER_SAMPLE), dtype=np.float32)
    samples[:, 0] = ts
    samples[:, 1:4] = rvws[:, 0, :]
    samples[:, 4:8] = integrate_rotation(rvws[:, 2, :], ts)
    return samples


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


__all__ = [
    "BALL_ENTRY",
    "DEFAULT_DT",
    "FLOATS_PER_SAMPLE",
    "FORMAT_VERSION",
    "HEADER",
    "ID_BYTES",
    "MAGIC",
    "BallFlag",
    "BallTrack",
    "Trajectory",
    "ball_samples",
    "decode_shot",
    "encode_shot",
    "encode_tracks",
    "events_json",
    "integrate_rotation",
    "shot_header",
]
