"""The Unreal viewer behind ``pt.show`` (package A7), tested with a fake Unreal.

Run as a script, this file is the fake Unreal. The tests point ``POOLTOOL_UNREAL_EXE``
at it, so :func:`ptserver.launch.launch_unreal` starts it with Unreal's command line,
the way it will start the real one. The fake connects, says ``hello`` in the mode its
command line names, decodes every ``show`` with :func:`ptserver.trajectory.decode_shot`
and writes what it got to the JSON file named by ``PT_FAKE_UNREAL_OUT``.
``PT_FAKE_UNREAL`` sets how it behaves:

- ``exit`` (the default): leaves after the first ``show`` without answering it, as
  when the user closes Unreal's window;
- ``ack``: answers every ``show`` with ``ack`` (the user pressed Esc) and waits for
  the next one, until the server closes the connection;
- ``crash``: exits with code 3 before connecting;
- ``silent``: never connects.
"""

from __future__ import annotations

import json
import os
import re
import subprocess
import sys
import time
from collections.abc import Iterator
from pathlib import Path
from typing import Any

import numpy as np
import pytest
from websockets.exceptions import ConnectionClosed
from websockets.sync.client import connect

import pooltool as pt
import pooltool.interact as interact
from ptserver import geometry, launch, viewer
from ptserver import protocol as P
from ptserver.trajectory import DEFAULT_DT, decode_shot, encode_shot

REPO = Path(__file__).resolve().parents[2]
FAKE_BEHAVIOUR = "PT_FAKE_UNREAL"
FAKE_OUT = "PT_FAKE_UNREAL_OUT"


# The fake Unreal ---------------------------------------------------------------------


def fake_unreal(argv: list[str]) -> int:
    """Play Unreal in viewer mode; see the module docstring"""
    behaviour = os.environ.get(FAKE_BEHAVIOUR, "exit")
    if behaviour == "crash":
        return 3
    if behaviour == "silent":
        time.sleep(60)
        return 0
    options = dict(arg[1:].split("=", 1) for arg in argv if arg.startswith("-Pt"))
    out = Path(os.environ[FAKE_OUT])
    record: dict[str, Any] = {
        "pid": os.getpid(),
        "argv": argv,
        "shows": [],
        "closed_by_server": False,
    }
    with connect(
        options["PtServer"], max_size=P.MAX_MESSAGE_BYTES, compression=None
    ) as ws:
        hello = P.make(
            P.MsgType.HELLO,
            id=1,
            protocol=P.PROTOCOL_VERSION,
            mode=options["PtMode"],
            client="fake Unreal",
        )
        ws.send(P.encode(hello))
        record["welcome"] = P.decode(ws.recv())
        try:
            while True:
                msg = P.decode(ws.recv())
                if msg[P.TYPE] != P.MsgType.SHOW:
                    continue
                blobs = [ws.recv() for _ in range(msg.get(P.BINARY_FOLLOWS, 0))]
                record["shows"].append(_received_show(msg, blobs))
                _write_json(out, record)
                if behaviour != "ack":
                    break
                ws.send(P.encode(P.reply(msg, P.MsgType.ACK)))
        except ConnectionClosed:
            record["closed_by_server"] = True
    _write_json(out, record)
    return 0


def _received_show(msg: dict[str, Any], blobs: list[str | bytes]) -> dict[str, Any]:
    trajectories = []
    for blob in blobs:
        if not isinstance(blob, bytes):
            raise TypeError("a trajectory frame must be a binary message")
        shot = decode_shot(blob)
        trajectories.append(
            {
                "dt": shot.dt,
                "balls": {
                    ball_id: {
                        "flags": track.flags,
                        "count": len(track.samples),
                        "first": track.samples[0].tolist(),
                        "last": track.samples[-1].tolist(),
                    }
                    for ball_id, track in shot.balls.items()
                },
            }
        )
    return {"message": msg, "trajectories": trajectories}


def _write_json(path: Path, record: dict[str, Any]) -> None:
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(record), encoding="utf-8")
    os.replace(tmp, path)


# Fixtures and helpers ----------------------------------------------------------------


@pytest.fixture(scope="module")
def shots() -> list[pt.System]:
    """Two different simulated shots"""
    systems = []
    for V0 in (1.5, 3.0):
        system = pt.System.example()
        system.cue.set_state(V0=V0)
        systems.append(pt.simulate(system))
    return systems


@pytest.fixture
def no_backend_variables(monkeypatch: pytest.MonkeyPatch) -> None:
    for variable in interact.BACKEND_VARIABLES:
        monkeypatch.delenv(variable, raising=False)


@pytest.fixture
def fake_out(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch, no_backend_variables: None
) -> Iterator[Path]:
    """Make this file Unreal; returns the JSON file the fake writes"""
    out = tmp_path / "fake_unreal.json"
    monkeypatch.setenv(launch.EXE_VARIABLE, str(Path(__file__).resolve()))
    monkeypatch.delenv(launch.PROJECT_VARIABLE, raising=False)
    monkeypatch.setenv(FAKE_OUT, str(out))
    monkeypatch.delenv(FAKE_BEHAVIOUR, raising=False)
    # The fake imports pooltool and ptserver from this tree, like the tests.
    path = [str(REPO), *filter(None, [os.environ.get("PYTHONPATH")])]
    monkeypatch.setenv("PYTHONPATH", os.pathsep.join(path))
    yield out
    viewer.close()


def _read(out: Path) -> dict[str, Any]:
    return json.loads(out.read_text(encoding="utf-8"))


def _assert_shot_arrived(
    header: dict[str, Any],
    trajectory: dict[str, Any],
    system: pt.System,
    index: int,
) -> None:
    """The header and the decoded frame are what the system says"""
    assert header["index"] == index
    assert header["dt"] == pytest.approx(DEFAULT_DT)
    assert header["duration"] == pytest.approx(system.t)
    assert [e["type"] for e in header["events"]] == [
        str(e.event_type) for e in system.events
    ]
    assert header["table"]["w"] == pytest.approx(system.table.w)
    assert header["table"]["l"] == pytest.approx(system.table.l)
    assert header["balls"] == [
        {
            "id": ball.id,
            "radius": pytest.approx(ball.params.R),
            "ball_set": ball.ballset.name if ball.ballset is not None else None,
        }
        for ball in system.balls.values()
    ]

    expected = decode_shot(encode_shot(system))
    assert trajectory["dt"] == pytest.approx(DEFAULT_DT)
    assert list(trajectory["balls"]) == list(system.balls)
    for ball_id, track in expected.balls.items():
        got = trajectory["balls"][ball_id]
        assert got["flags"] == track.flags
        assert got["count"] == len(track.samples)
        np.testing.assert_allclose(got["first"], track.samples[0])
        np.testing.assert_allclose(got["last"], track.samples[-1])


def _process_of_next_launch(monkeypatch: pytest.MonkeyPatch) -> list[Any]:
    """Collects the processes ``launch_unreal`` starts from now on"""
    started: list[Any] = []
    real = launch.launch_unreal

    def launch_and_keep(*args: Any, **kwargs: Any) -> Any:
        started.append(real(*args, **kwargs))
        return started[-1]

    monkeypatch.setattr(launch, "launch_unreal", launch_and_keep)
    return started


# With the fake Unreal ----------------------------------------------------------------


def test_pt_show_sends_a_system_to_unreal(
    fake_out: Path, monkeypatch: pytest.MonkeyPatch, shots: list[pt.System]
):
    """``POOLTOOL_VIEWER=unreal``: ``pt.show`` starts Unreal in viewer mode, sends the
    shot with its trajectory frame, and returns when Unreal leaves"""
    monkeypatch.setenv("POOLTOOL_VIEWER", "unreal")
    pt.show(shots[0], title="one shot")

    record = _read(fake_out)
    server, mode = record["argv"]
    assert re.fullmatch(r"-PtServer=ws://127\.0\.0\.1:\d+", server)
    assert mode == "-PtMode=viewer"
    assert record["welcome"]["type"] == P.MsgType.WELCOME
    assert record["welcome"]["mode"] == P.Mode.VIEWER

    (show,) = record["shows"]
    msg = show["message"]
    assert msg["type"] == P.MsgType.SHOW
    assert isinstance(msg["id"], int)
    assert msg["title"] == "one shot"
    assert msg["camera"] is None
    assert msg["parallel"] is False
    assert msg["binary_follows"] == 1
    (header,) = msg["shots"]
    (trajectory,) = show["trajectories"]
    _assert_shot_arrived(header, trajectory, shots[0], 0)

    assert record["closed_by_server"] is False
    assert viewer._session is None, "Unreal left, so the session is over"


def test_multisystem_in_parallel_mode_then_the_same_unreal_again(
    fake_out: Path, monkeypatch: pytest.MonkeyPatch, shots: list[pt.System]
):
    """A MultiSystem arrives as a shot list; after ``ack`` the next show reuses the
    running Unreal, and ``close`` makes it quit"""
    monkeypatch.setenv(FAKE_BEHAVIOUR, "ack")
    multisystem = pt.MultiSystem()
    for system in shots:
        multisystem.append(system)
    camera = {"position": [0.5, -1, 1.5], "look_at": [0.5, 1.0, 0.0], "fov": 60}

    viewer.show(
        multisystem,
        title="two shots",
        camera_state=camera,
        parallel=True,
        extra_args=["-windowed"],
    )

    first = _read(fake_out)
    assert first["argv"][1:] == ["-PtMode=viewer", "-windowed"]
    (show,) = first["shows"]
    msg = show["message"]
    assert msg["title"] == "two shots"
    assert msg["camera"] == {
        "position": [0.5, -1.0, 1.5],
        "look_at": [0.5, 1.0, 0.0],
        "fov": 60.0,
    }
    assert msg["parallel"] is True
    assert msg["binary_follows"] == len(shots) == len(show["trajectories"])
    for index, system in enumerate(shots):
        _assert_shot_arrived(
            msg["shots"][index], show["trajectories"][index], system, index
        )

    session = viewer._session
    assert session is not None and session.alive()
    pt.show(shots[1], backend="unreal")

    second = _read(fake_out)
    assert second["pid"] == first["pid"], "the running Unreal is reused"
    assert len(second["shows"]) == 2
    again = second["shows"][1]
    assert again["message"]["id"] != msg["id"]
    assert again["message"]["title"] == ""
    _assert_shot_arrived(
        again["message"]["shots"][0], again["trajectories"][0], shots[1], 0
    )

    viewer.close()
    assert _read(fake_out)["closed_by_server"] is True
    assert session.process.returncode == 0
    assert viewer._session is None


def test_unreal_that_exits_before_hello(
    fake_out: Path, monkeypatch: pytest.MonkeyPatch, shots: list[pt.System]
):
    monkeypatch.setenv(FAKE_BEHAVIOUR, "crash")
    with pytest.raises(RuntimeError, match="exited with code 3 before it said hello"):
        viewer.show(shots[0])
    assert viewer._session is None
    assert not fake_out.exists()


def test_unreal_that_never_says_hello_is_stopped(
    fake_out: Path, monkeypatch: pytest.MonkeyPatch, shots: list[pt.System]
):
    monkeypatch.setenv(FAKE_BEHAVIOUR, "silent")
    started = _process_of_next_launch(monkeypatch)
    with pytest.raises(TimeoutError, match="did not say hello"):
        viewer.show(shots[0], timeout=1.0)
    (process,) = started
    assert process.poll() is not None, "the silent Unreal was killed"
    assert viewer._session is None


def test_without_unreal_the_error_says_where_to_set_it(
    monkeypatch: pytest.MonkeyPatch, tmp_path: Path, shots: list[pt.System]
):
    monkeypatch.delenv(launch.EXE_VARIABLE, raising=False)
    started = _process_of_next_launch(monkeypatch)
    with pytest.raises(FileNotFoundError, match=launch.EXE_VARIABLE):
        viewer.show(shots[0])
    missing = tmp_path / "PoolToolUE.exe"
    with pytest.raises(FileNotFoundError, match="Unreal not found"):
        viewer.show(shots[0], executable=missing)
    assert started == []
    assert viewer._session is None


# The show message, without Unreal ----------------------------------------------------


def test_a_shot_that_was_not_simulated_stands_still():
    system = pt.System.example()
    msg, frames = viewer.show_message(system)
    (header,) = msg["shots"]
    assert header["duration"] == 0.0
    assert header["events"] == []
    (frame,) = frames
    trajectory = decode_shot(frame)
    assert list(trajectory.balls) == list(system.balls)
    for ball_id, track in trajectory.balls.items():
        assert track.samples.shape == (2, 8)
        np.testing.assert_allclose(track.samples[:, 0], 0.0)
        for sample in track.samples:
            np.testing.assert_allclose(
                sample[1:4], system.balls[ball_id].state.rvw[0], rtol=1e-6
            )
            np.testing.assert_allclose(sample[4:], [1, 0, 0, 0])


def test_show_message_refuses_what_it_cannot_show(shots: list[pt.System]):
    with pytest.raises(ValueError, match="nothing to show"):
        viewer.show_message(pt.MultiSystem())
    with pytest.raises(TypeError, match="expected System objects"):
        viewer.show_message([shots[0], "not a shot"])  # type: ignore[list-item]
    with pytest.raises(TypeError, match="expected a System"):
        viewer.show_message(42)  # type: ignore[arg-type]
    with pytest.raises(ValueError, match="position"):
        viewer.show_message(shots[0], camera_state={"position": [0, 0]})
    with pytest.raises(ValueError, match="fov"):
        camera = {"position": [0, 0, 1], "look_at": [0, 1, 0], "fov": 0}
        viewer.show_message(shots[0], camera_state=camera)
    with pytest.raises(ValueError, match="dt"):
        viewer.show_message(shots[0], dt=0.0)


def test_a_camera_state_goes_through_geometry(
    monkeypatch: pytest.MonkeyPatch, shots: list[pt.System]
):
    """pooltool's ``CameraState`` is A5's to convert (``geometry.camera_json``)"""
    converted = {"position": [1.0, 2.0, 3.0], "look_at": [0.0, 0.0, 0.0]}
    camera_state = object()
    seen: list[object] = []

    def camera_json(state: object) -> dict[str, Any]:
        seen.append(state)
        return converted

    monkeypatch.setattr(geometry, "camera_json", camera_json)
    msg, _ = viewer.show_message(shots[0], camera_state=camera_state)  # type: ignore[arg-type]
    assert seen == [camera_state]
    assert msg["camera"] == converted


# The pt.show hook --------------------------------------------------------------------

DEFAULT_IS_PANDA3D = """
import sys

import pooltool as pt
import pooltool.ani.animate as animate

calls = []


class FakeShotViewer:
    def show(self, *args, **kwargs):
        calls.append([list(args), kwargs])


animate.ShotViewer = FakeShotViewer
pt.show("a shot", title="t")
assert calls == [[["a shot"], {"title": "t"}]], calls
loaded = sorted(name for name in sys.modules if name.split(".")[0] == "ptserver")
assert not loaded, loaded
print("panda3d")
"""


def test_the_default_stays_panda3d_and_loads_no_ptserver():
    env = {k: v for k, v in os.environ.items() if k not in interact.BACKEND_VARIABLES}
    result = subprocess.run(
        [sys.executable, "-c", DEFAULT_IS_PANDA3D],
        check=False,
        cwd=REPO,
        env=env,
        capture_output=True,
        text=True,
        timeout=120,
    )
    assert result.returncode == 0, result.stderr
    assert result.stdout.strip().splitlines()[-1] == "panda3d"


@pytest.fixture
def recorders(
    monkeypatch: pytest.MonkeyPatch, no_backend_variables: None
) -> dict[str, list[Any]]:
    """Both front ends replaced by recorders: what each was asked to show"""
    pytest.importorskip("panda3d")
    import pooltool.ani.animate as animate

    calls: dict[str, list[Any]] = {"panda3d": [], "unreal": []}

    class FakeShotViewer:
        def show(self, *args: Any, **kwargs: Any) -> None:
            calls["panda3d"].append((args, kwargs))

    def show_in_unreal(*args: Any, **kwargs: Any) -> None:
        calls["unreal"].append((args, kwargs))

    monkeypatch.setattr(animate, "ShotViewer", FakeShotViewer)
    monkeypatch.setattr(interact, "_shot_viewer", None)
    monkeypatch.setattr(viewer, "show", show_in_unreal)
    return calls


def test_backend_argument_and_variables_choose_the_front_end(
    recorders: dict[str, list[Any]], monkeypatch: pytest.MonkeyPatch
):
    pt.show("shot", "title", backend="unreal", parallel=True)
    assert recorders["unreal"] == [(("shot", "title"), {"parallel": True})]

    monkeypatch.setenv("POOLTOOL_FRONTEND", "unreal")
    pt.show("by frontend")
    monkeypatch.setenv("POOLTOOL_VIEWER", "Unreal")
    pt.show("by viewer")
    assert [args for args, _ in recorders["unreal"][1:]] == [
        ("by frontend",),
        ("by viewer",),
    ]

    monkeypatch.setenv("POOLTOOL_VIEWER", "panda3d")
    pt.show("viewer variable first")
    pt.show("argument first", backend="panda3d")
    assert recorders["panda3d"] == [
        (("viewer variable first",), {}),
        (("argument first",), {}),
    ]
    assert len(recorders["unreal"]) == 3


def test_unknown_front_end_is_an_error(
    recorders: dict[str, list[Any]], monkeypatch: pytest.MonkeyPatch
):
    with pytest.raises(ValueError, match="backend='vulkan'"):
        pt.show("shot", backend="vulkan")
    monkeypatch.setenv("POOLTOOL_VIEWER", "ogre")
    with pytest.raises(ValueError, match="POOLTOOL_VIEWER='ogre'"):
        pt.show("shot")
    assert recorders == {"panda3d": [], "unreal": []}


def test_interact_still_offers_game_and_shot_viewer():
    pytest.importorskip("panda3d")
    from pooltool.ani.animate import Game, ShotViewer

    assert interact.Game is Game
    assert interact.ShotViewer is ShotViewer
    with pytest.raises(AttributeError):
        interact.NoSuchThing  # noqa: B018


if __name__ == "__main__":
    sys.exit(fake_unreal(sys.argv[1:]))
