"""Trajectory frames (package A3): samples, pocket drops, off-table tails, fixtures.

Every game type is simulated and encoded; pocketed balls must end below the cloth, a
ball that leaves the table must carry its tail, and the golden fixtures under
``ue/fixtures/`` must be what the generator makes now.
"""

from __future__ import annotations

import dataclasses
import json
import struct
from pathlib import Path

import numpy as np
import pytest

import pooltool.constants as const
from pooltool.ani import off_table
from pooltool.evolution.continuous import continuize_ball
from pooltool.evolution.event_based.simulate import simulate
from pooltool.game.datatypes import GameType
from pooltool.system.datatypes import System
from ptserver.trajectory import (
    BALL_ENTRY,
    FIXTURE_DIR,
    FIXTURE_TOLERANCE,
    FLOATS_PER_SAMPLE,
    HEADER,
    BallFlag,
    FixtureSpec,
    ball_samples,
    benchmark,
    build_fixture_system,
    decode_shot,
    encode_shot,
    encode_tracks,
    fixture_files,
    fixture_specs,
    integrate_rotation,
    main,
    sample_track,
    shot_header,
    shot_tracks,
    slerp,
    to_unreal_position,
    to_unreal_quat,
    write_fixtures,
)

SPECS = {spec.name: spec for spec in fixture_specs()}

EIGHT_BALL_POT = FixtureSpec(
    "eightball_pot",
    "Eight ball: the cue ball pots the 1 ball in the lower-left corner pocket.",
    "EIGHTBALL",
    "SEVEN_FOOT_SHOWOOD",
    {"cue": (0.6 / 0.9906, 0.6 / 1.9812), "1": (0.2 / 0.9906, 0.2 / 1.9812)},
    "cue",
    {"V0": 2.5, "theta": 0.0, "a": 0.0, "b": 0.0},
    aim="1",
)

BY_GAME_TYPE: dict[GameType, FixtureSpec] = {
    GameType.THREECUSHION: SPECS["threecushion_spin"],
    GameType.NINEBALL: SPECS["pool_pot"],
    GameType.EIGHTBALL: EIGHT_BALL_POT,
    GameType.SNOOKER: SPECS["snooker_pot"],
    GameType.SUMTOTHREE: SPECS["sumtothree_draw"],
}

_systems: dict[str, System] = {}


def simulated(spec: FixtureSpec) -> System:
    if spec.name not in _systems:
        _systems[spec.name] = build_fixture_system(spec)
    return _systems[spec.name]


def test_every_game_type_has_a_spec():
    assert set(BY_GAME_TYPE) == set(GameType)
    assert {spec.game_type for spec in BY_GAME_TYPE.values()} == {
        game_type.name for game_type in GameType
    }


def check_frame(system: System, data: bytes, dt: float = 0.01) -> None:
    """What every encoded shot satisfies"""
    frame = decode_shot(data)
    assert frame.version == 1
    assert frame.dt == pytest.approx(dt)
    assert list(frame.balls) == list(system.balls)
    for ball_id, track in frame.balls.items():
        samples = track.samples
        assert samples.dtype == np.float32
        assert samples.shape[1] == FLOATS_PER_SAMPLE
        assert len(samples) >= 2
        assert np.isfinite(samples).all()
        assert samples[0, 0] == 0.0
        assert (np.diff(samples[:, 0]) >= 0).all(), ball_id
        # Unit quaternions, the identity first
        assert np.allclose(np.linalg.norm(samples[:, 4:8], axis=1), 1.0, atol=1e-5)
        assert np.allclose(samples[0, 4:8], [1, 0, 0, 0])
        assert np.allclose(samples[0, 1:4], system.balls[ball_id].history.rvws[0, 0])


@pytest.mark.parametrize("game_type", list(GameType), ids=lambda g: g.name)
def test_each_game_type_encodes_and_decodes(game_type: GameType):
    spec = BY_GAME_TYPE[game_type]
    system = simulated(spec)
    check_frame(system, encode_shot(system))


@pytest.mark.parametrize("game_type", list(GameType), ids=lambda g: g.name)
def test_unpocketed_balls_are_the_plain_continuized_motion(game_type: GameType):
    system = simulated(BY_GAME_TYPE[game_type])
    tracks, flags = shot_tracks(system)
    for ball_id, ball in system.balls.items():
        if flags[ball_id]:
            continue
        assert np.array_equal(tracks[ball_id], ball_samples(ball))
        assert len(tracks[ball_id]) == len(continuize_ball(ball, 0.01))


@pytest.mark.parametrize(
    "game_type",
    [GameType.NINEBALL, GameType.EIGHTBALL, GameType.SNOOKER],
    ids=lambda g: g.name,
)
def test_pocketed_ball_falls_below_the_cloth(game_type: GameType):
    system = simulated(BY_GAME_TYPE[game_type])
    tracks, flags = shot_tracks(system)
    pots = [e for e in system.events if e.event_type == "ball_pocket"]
    assert pots, "the shot is meant to pot a ball"
    for event in pots:
        ball_id = event.agents[0].id
        samples = tracks[ball_id]
        pocket = system.table.pockets[event.agents[1].id]
        R = system.balls[ball_id].params.R

        assert flags[ball_id] == BallFlag.POCKETED
        # Ends on the pocket floor, at the pocket's centre, at rest
        assert samples[-1, 3] == pytest.approx(-pocket.depth, abs=1e-6)
        assert samples[-1, 3] < 0.0
        assert samples[-1, 1:3] == pytest.approx(pocket.center[:2], abs=1e-5)
        # The drop starts at the event, on the cloth, and takes a fall's time
        at_event = int(np.argmin(np.abs(samples[:, 0] - event.time)))
        assert samples[at_event, 0] == pytest.approx(event.time, abs=1e-6)
        assert samples[at_event, 3] == pytest.approx(R, abs=1e-6)
        fall = np.sqrt(2 * (R + pocket.depth) / system.balls[ball_id].params.g)
        assert samples[-1, 0] == pytest.approx(event.time + fall, abs=1e-5)
        # Falls monotonically, no jump larger than free fall allows in one step
        z = samples[at_event:, 3]
        assert (np.diff(z) <= 1e-7).all()
        assert (
            np.abs(np.diff(z)).max()
            <= 0.5 * system.balls[ball_id].params.g * (2 * fall) * 0.011 + 1e-6
        )
        # No teleport: steps in the xy-plane stay small as well
        xy = np.diff(samples[at_event:, 1:3], axis=0)
        assert np.linalg.norm(xy, axis=1).max() < 0.05


def test_pocket_drop_keeps_the_spin_until_landing():
    system = simulated(SPECS["pool_pot"])
    samples, _ = shot_tracks(system)
    quats = samples["1"][:, 4:8]
    assert np.allclose(np.linalg.norm(quats, axis=1), 1.0, atol=1e-5)
    # The ball still turns while it falls: its orientation changes over the drop
    event = next(e for e in system.events if e.event_type == "ball_pocket")
    i = int(np.argmin(np.abs(samples["1"][:, 0] - event.time)))
    assert abs(float(np.dot(quats[i], quats[-1]))) < 1.0 - 1e-9


def test_ball_gone_before_the_shot_is_absent():
    """Wave D (C2): a ball pocketed in an earlier shot is hidden for the whole next shot"""
    first = simulated(SPECS["pool_pot"])
    assert first.balls["1"].state.s == const.pocketed
    second = first.copy()
    second.reset_history()
    second.cue.set_state(V0=1.0, phi=0.0, theta=0.0, a=0.0, b=0.0)
    simulate(second, inplace=True)
    tracks, flags = shot_tracks(second)
    assert flags["1"] & BallFlag.ABSENT
    assert not flags["cue"] & BallFlag.ABSENT
    end = float(tracks["cue"][-1, 0])
    for t in (0.0, 0.5 * end, end + 1.0):
        assert sample_track(tracks["1"], t, flags["1"])[2] is False
    assert sample_track(tracks["cue"], 0.0, flags["cue"])[2] is True
    # Through the frame and back, the flag stays.
    assert (
        decode_shot(encode_tracks(tracks, 0.01, flags)).balls["1"].flags == flags["1"]
    )


def test_ball_leaving_the_table_gets_the_off_table_tail():
    system = simulated(SPECS["pool_off_table"])
    tracks, flags = shot_tracks(system)
    assert flags["cue"] == BallFlag.LEFT_TABLE
    assert flags["1"] == 0
    crossing = off_table.crossing_event(system, "cue")
    assert crossing is not None
    samples = tracks["cue"]
    assert samples[-1, 0] == pytest.approx(
        crossing.time + off_table.TAIL_DURATION, abs=1e-5
    )
    assert samples[-1, 0] > system.t  # the tail runs past the last event
    # It comes down outside the playing surface, below the cloth, and halts
    assert not (
        0 <= samples[-1, 1] <= system.table.w and 0 <= samples[-1, 2] <= system.table.l
    )
    assert samples[-1, 3] < 0.0
    # The exit state is there as a sample
    exit_row = np.argmin(np.abs(samples[:, 0] - crossing.time))
    assert samples[exit_row, 0] == pytest.approx(crossing.time, abs=1e-6)
    check_frame(system, encode_shot(system))


def test_off_table_needs_a_box_only_when_a_ball_leaves():
    system = simulated(SPECS["pool_off_table"])
    from ptserver.trajectory import ball_track

    with pytest.raises(ValueError, match="box"):
        ball_track(system, "cue", 0.01, None)
    samples, flags = ball_track(system, "1", 0.01, None)
    assert flags == 0 and len(samples) > 2


def test_unsimulated_system_is_refused():
    with pytest.raises(ValueError, match="simulated"):
        encode_shot(System.example())


def test_encode_decode_round_trip_with_flags_and_ids():
    rng = np.random.default_rng(3)
    tracks = {
        "cue": rng.random((5, 8)).astype(np.float32),
        "ünï": rng.random((2, 8)).astype(np.float32),
        "x" * 32: rng.random((3, 8)).astype(np.float32),
    }
    flags = {"cue": 0, "ünï": BallFlag.POCKETED, "x" * 32: BallFlag.LEFT_TABLE}
    data = encode_tracks(tracks, 0.02, flags)
    assert len(data) == HEADER.size + 3 * BALL_ENTRY.size + 4 * 10 * 8
    frame = decode_shot(data)
    assert frame.dt == pytest.approx(0.02)
    for ball_id, samples in tracks.items():
        assert frame.balls[ball_id].flags == flags[ball_id]
        assert np.array_equal(frame.balls[ball_id].samples, samples)
    assert list(frame.balls) == list(tracks)


def test_encoding_is_little_endian_with_the_documented_header():
    data = encode_tracks({"a": np.zeros((2, 8), np.float32)}, 0.01)
    assert data[:4] == b"PTTR"
    assert struct.unpack_from("<HH", data, 4) == (1, 1)
    assert struct.unpack_from("<f", data, 8)[0] == pytest.approx(0.01)
    assert struct.unpack_from("<I", data, 12)[0] == 0


@pytest.mark.parametrize(
    ("mutate", "message"),
    [
        (lambda d: b"XXXX" + d[4:], "magic"),
        (lambda d: d[:4] + struct.pack("<H", 2) + d[6:], "version"),
        (lambda d: d[:10], "no header|ball table"),
        (lambda d: d[:-4], "ends inside"),
        (lambda d: d + b"\0", "after the last sample"),
    ],
)
def test_decode_rejects_malformed_frames(mutate, message: str):
    data = encode_tracks({"a": np.zeros((2, 8), np.float32)}, 0.01)
    with pytest.raises(ValueError, match=message):
        decode_shot(mutate(data))


def test_long_ball_id_is_refused():
    with pytest.raises(ValueError, match="longer"):
        encode_tracks({"é" * 17: np.zeros((2, 8), np.float32)}, 0.01)


def test_shot_header_carries_events():
    system = simulated(SPECS["pool_pot"])
    header = shot_header(system, 0.01, index=3)
    assert header["index"] == 3 and header["dt"] == 0.01
    assert header["duration"] == pytest.approx(system.t)
    assert any(e["type"] == "ball_pocket" for e in header["events"])


def _rotate_pooltool(q: np.ndarray, v: np.ndarray) -> np.ndarray:
    w, x, y, z = q
    m = np.array(
        [
            [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
        ]
    )
    return m @ v


def _rotate_fquat(q: list[float], v: np.ndarray) -> np.ndarray:
    """Unreal's ``FQuat::RotateVector``: ``V + W * T + Q.xyz x T``, ``T = 2 Q.xyz x V``"""
    x, y, z, w = q
    u = np.array([x, y, z])
    t = 2 * np.cross(u, v)
    return v + w * t + np.cross(u, t)


def test_unreal_conversion_matches_rotation_matrices():
    rng = np.random.default_rng(11)
    for _ in range(50):
        q = rng.normal(size=4)
        q /= np.linalg.norm(q)
        v = rng.normal(size=3)
        expected = to_unreal_position(_rotate_pooltool(q, v))
        got = _rotate_fquat(to_unreal_quat(q), np.array(to_unreal_position(v)))
        assert got == pytest.approx(expected, abs=1e-9)
    # The contract's check: +90 degrees about z turns pooltool x into y, which is
    # Unreal +Y into +X
    s = np.sqrt(0.5)
    turned = _rotate_fquat(to_unreal_quat([s, 0, 0, s]), np.array([0.0, 1.0, 0.0]))
    assert turned == pytest.approx([1.0, 0.0, 0.0], abs=1e-12)


def test_integrate_rotation_matches_pooltools_renderer_math():
    pytest.importorskip("panda3d")
    from pooltool.ani.utils import as_quaternion

    system = simulated(SPECS["threecushion_spin"])
    rvws, _, ts = continuize_ball(system.balls["white"], 0.01).vectorize()
    assert np.allclose(
        integrate_rotation(rvws[:, 2, :], ts), as_quaternion(rvws[:, 2, :], ts)
    )


def test_sample_track_follows_playback_rules():
    samples = np.zeros((3, 8), np.float32)
    samples[:, 0] = [0.0, 1.0, 3.0]
    samples[:, 1] = [0.0, 1.0, 5.0]
    samples[:, 4] = 1.0
    samples[2, 4:8] = [np.cos(np.pi / 4), 0, 0, np.sin(np.pi / 4)]  # 90 degrees about z

    pos, quat, visible = sample_track(samples, 0.5)
    assert pos == pytest.approx([0.5, 0, 0]) and quat == pytest.approx([1, 0, 0, 0])
    assert visible
    pos, quat, _ = sample_track(samples, 2.0)  # halfway along the second span
    assert pos[0] == pytest.approx(3.0)
    assert quat == pytest.approx([np.cos(np.pi / 8), 0, 0, np.sin(np.pi / 8)])
    # Holds before the first sample and after the last; hidden after if flagged
    assert sample_track(samples, -1.0)[0][0] == 0.0
    assert sample_track(samples, 9.0)[0][0] == 5.0
    assert sample_track(samples, 9.0)[2] is True
    assert sample_track(samples, 9.0, BallFlag.POCKETED)[2] is False
    assert sample_track(samples, 3.0, BallFlag.LEFT_TABLE)[2] is True  # at the last t


def test_slerp_takes_the_shortest_path():
    q0 = np.array([1.0, 0, 0, 0])
    q1 = -np.array([np.cos(0.2), 0, 0, np.sin(0.2)])  # same rotation as +q1
    mid = slerp(q0, q1, 0.5)
    assert abs(mid[0]) == pytest.approx(np.cos(0.1))
    assert abs(mid[3]) == pytest.approx(np.sin(0.1))


# ---------------------------------------------------------------------------------
# Fixtures


def test_fixtures_are_small_and_complete():
    names = {spec.name for spec in fixture_specs()}
    assert len(names) >= 5
    total = 0
    for name in names:
        for suffix in (".pttr", ".json", ".expected.json"):
            path = FIXTURE_DIR / f"{name}{suffix}"
            assert path.is_file(), path
            total += path.stat().st_size
    assert total < 2_000_000


def test_fixtures_cover_every_kind_of_motion():
    flags = {}
    for spec in fixture_specs():
        message = json.loads((FIXTURE_DIR / f"{spec.name}.json").read_text("utf-8"))
        flags[spec.name] = message["fixture"]["flags"]
    assert any(f & BallFlag.POCKETED for name in flags for f in flags[name].values())
    assert any(f & BallFlag.LEFT_TABLE for name in flags for f in flags[name].values())
    assert {spec.game_type for spec in fixture_specs()} >= {
        "THREECUSHION",
        "NINEBALL",
        "SNOOKER",
        "SUMTOTHREE",
    }


@pytest.mark.parametrize("name", sorted(SPECS))
def test_committed_fixture_is_consistent(name: str):
    frame = decode_shot((FIXTURE_DIR / f"{name}.pttr").read_bytes())
    message = json.loads((FIXTURE_DIR / f"{name}.json").read_text("utf-8"))
    expected = json.loads((FIXTURE_DIR / f"{name}.expected.json").read_text("utf-8"))
    assert message["type"] == "shot" and message["binary_follows"] == 1
    assert message["fixture"]["ball_ids"] == list(frame.balls)
    assert (
        message["fixture"]["frame_bytes"]
        == (FIXTURE_DIR / f"{name}.pttr").stat().st_size
    )
    assert expected["tolerance"] == FIXTURE_TOLERANCE
    assert list(expected["balls"]) == list(frame.balls)
    for ball_id, entry in expected["balls"].items():
        track = frame.balls[ball_id]
        assert entry["flags"] == track.flags
        assert entry["sample_count"] == len(track.samples)
        for sample in entry["samples"]:
            row = track.samples[sample["index"]]
            assert row[0] == pytest.approx(sample["t"], abs=1e-9)
            assert row[1:4] == pytest.approx(sample["position"], abs=1e-9)
            assert row[4:8] == pytest.approx(sample["quaternion"], abs=1e-9)
        for at in entry["at_time"]:
            pos, quat, visible = sample_track(track.samples, at["t"], track.flags)
            assert visible == at["visible"]
            assert pos == pytest.approx(at["pooltool"]["position"], abs=1e-9)
            assert quat == pytest.approx(at["pooltool"]["quaternion"], abs=1e-9)
            assert at["unreal"]["position_cm"] == pytest.approx(
                to_unreal_position(pos), abs=1e-7
            )
            assert at["unreal"]["quat_xyzw"] == pytest.approx(
                to_unreal_quat(quat), abs=1e-9
            )


@pytest.mark.parametrize("name", sorted(SPECS))
def test_regenerated_fixture_matches_the_committed_one(name: str):
    """The fixtures are what the generator makes today (within float noise)"""
    files = fixture_files(SPECS[name])
    new = decode_shot(files[f"{name}.pttr"])
    old = decode_shot((FIXTURE_DIR / f"{name}.pttr").read_bytes())
    assert list(new.balls) == list(old.balls)
    for ball_id in old.balls:
        assert new.balls[ball_id].flags == old.balls[ball_id].flags
        assert new.balls[ball_id].samples.shape == old.balls[ball_id].samples.shape
        assert np.allclose(
            new.balls[ball_id].samples, old.balls[ball_id].samples, atol=1e-4
        )


def test_the_generator_writes_every_file(tmp_path: Path):
    assert main(["fixtures", "--out", str(tmp_path)]) == 0
    assert len(list(tmp_path.iterdir())) == 3 * len(fixture_specs())
    for spec in fixture_specs():
        assert (tmp_path / f"{spec.name}.pttr").stat().st_size > HEADER.size
    # A second run overwrites identically
    before = {p.name: p.read_bytes() for p in tmp_path.iterdir()}
    write_fixtures(tmp_path)
    assert before == {p.name: p.read_bytes() for p in tmp_path.iterdir()}


def test_fixture_specs_do_not_change_when_the_geometry_does():
    spec = dataclasses.replace(SPECS["pool_pot"], name="again")
    first = decode_shot(fixture_files(spec)["again.pttr"])
    second = decode_shot(fixture_files(spec)["again.pttr"])
    for ball_id in first.balls:
        assert np.array_equal(
            first.balls[ball_id].samples, second.balls[ball_id].samples
        )


def test_benchmark_reports_sizes():
    rows = benchmark(repeat=1)
    assert [row["shot"] for row in rows] == ["three balls", "16-ball break"]
    assert rows[0]["balls"] == 3 and rows[1]["balls"] == 16
    for row in rows:
        assert row["bytes"] == (HEADER.size + 40 * row["balls"] + 32 * row["samples"])
