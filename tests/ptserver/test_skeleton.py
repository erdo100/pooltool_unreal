"""The ptserver skeleton (package A0): transport, envelope, dispatch and the codecs.

The server runs in this process on a background thread; the tests talk to it with
websockets' synchronous client, the way Unreal will talk to it over the socket.
"""

from __future__ import annotations

import asyncio
import json
import subprocess
import sys
import threading
from collections.abc import Iterator
from pathlib import Path
from typing import Any

import numpy as np
import pytest
from websockets.exceptions import ConnectionClosed
from websockets.sync.client import ClientConnection, connect

import pooltool as pt
from pooltool.events.datatypes import EventType
from ptserver import protocol as P
from ptserver.frames import decode_image, encode_image
from ptserver.launch import unreal_command
from ptserver.server import BackgroundServer, Connection, Message, serve_in_background
from ptserver.trajectory import (
    FLOATS_PER_SAMPLE,
    BallFlag,
    decode_shot,
    encode_shot,
    integrate_rotation,
    shot_header,
)

TIMEOUT = 10.0
REPO = Path(__file__).resolve().parents[2]


@pytest.fixture(scope="module")
def simulated() -> pt.System:
    return pt.simulate(pt.System.example())


@pytest.fixture
def background() -> Iterator[BackgroundServer]:
    with serve_in_background(P.Mode.GAME) as bg:
        yield bg


def _send(ws: ClientConnection, msg: dict[str, Any]) -> None:
    ws.send(P.encode(msg))


def _receive(ws: ClientConnection) -> dict[str, Any]:
    frame = ws.recv(timeout=TIMEOUT)
    assert isinstance(frame, str), "expected a JSON message"
    return P.decode(frame)


def _hello(ws: ClientConnection, mode: str = P.Mode.GAME) -> dict[str, Any]:
    _send(ws, P.make(P.MsgType.HELLO, id=1, protocol=1, mode=mode, client="pytest"))
    return _receive(ws)


def test_hello_welcome(background: BackgroundServer):
    assert background.url == f"ws://127.0.0.1:{background.port}"
    with connect(background.url) as ws:
        welcome = _hello(ws)
    assert welcome["type"] == P.MsgType.WELCOME
    assert welcome["re"] == 1
    assert welcome["protocol"] == P.PROTOCOL_VERSION
    assert welcome["mode"] == P.Mode.GAME
    assert welcome["ready"] is True
    assert welcome["pooltool_version"] == pt.__version__
    assert "THREECUSHION" in welcome["game_types"]
    assert "SEVEN_FOOT_SHOWOOD" in welcome["tables"]
    for key in ("table", "ball_set", "ball_radius"):
        assert key in welcome


def test_unknown_type_is_an_error_and_the_connection_survives(
    background: BackgroundServer,
):
    with connect(background.url) as ws:
        _hello(ws)
        _send(ws, {"type": "no_such_message", "id": 2})
        error = _receive(ws)
        assert error == {
            "type": P.MsgType.ERROR,
            "code": P.ErrorCode.UNKNOWN_TYPE,
            "message": "unknown message type 'no_such_message'",
            "re": 2,
        }
        ws.send("not json")
        assert _receive(ws)["code"] == P.ErrorCode.BAD_MESSAGE
        _send(ws, {"type": "no_such_message", "id": 3})
        assert _receive(ws)["re"] == 3


def test_nothing_before_hello(background: BackgroundServer):
    with connect(background.url) as ws:
        _send(ws, {"type": P.MsgType.SHOOT, "id": 5})
        error = _receive(ws)
    assert error["code"] == P.ErrorCode.NOT_ALLOWED
    assert error["re"] == 5


def test_protocol_and_mode_mismatch(background: BackgroundServer):
    with connect(background.url) as ws:
        _send(ws, P.make(P.MsgType.HELLO, id=1, protocol=99, mode=P.Mode.GAME))
        assert _receive(ws)["code"] == P.ErrorCode.PROTOCOL_MISMATCH
        with pytest.raises(ConnectionClosed):  # the server hangs up
            ws.recv(timeout=TIMEOUT)
    with connect(background.url) as ws:
        error = _hello(ws, mode=P.Mode.VIEWER)
        assert error["code"] == P.ErrorCode.NOT_ALLOWED


def test_a_failed_hello_leaves_the_connection_ungreeted(background: BackgroundServer):
    """E2.7: a hello with a bad field is an error and changes nothing: game requests stay
    refused, and a correct hello afterwards is welcomed."""
    with connect(background.url) as ws:
        _send(ws, P.make(P.MsgType.HELLO, id=1, protocol=1, mode=P.Mode.GAME, client=5))
        assert _receive(ws)["code"] == P.ErrorCode.INVALID_FIELD
        _send(ws, P.make(P.MsgType.NEW_GAME, id=2, game_type="NINEBALL"))
        refused = _receive(ws)
        assert refused["code"] == P.ErrorCode.NOT_ALLOWED and refused["re"] == 2
        assert _hello(ws)["type"] == P.MsgType.WELCOME


@pytest.mark.parametrize(
    "origin",
    [
        "http://evil.example",
        "https://localhost:8080",
        "null",
        "file://",
        "http://127.0.0.1",  # a page served from the user's own machine
    ],
)
def test_a_web_page_cannot_connect(background: BackgroundServer, origin: str):
    """E2.1: browsers send Origin on every WebSocket handshake and apply no CORS to it"""
    from websockets.exceptions import InvalidStatus

    with (
        pytest.raises(InvalidStatus) as refused,
        connect(background.url, origin=origin),  # type: ignore[arg-type]
    ):
        pass
    assert refused.value.response.status_code == 403


@pytest.mark.parametrize(
    ("origin", "headers"),
    [
        (None, None),  # Python's websockets: no Origin at all
        ("http://127.0.0.1", {P.CLIENT_HEADER: "PoolToolUE"}),  # Unreal's libwebsockets
    ],
)
def test_unreal_and_scripts_still_connect(
    background: BackgroundServer, origin: str | None, headers: dict[str, str] | None
):
    with connect(
        background.url,
        origin=origin,  # type: ignore[arg-type]
        additional_headers=headers,
    ) as ws:
        assert _hello(ws)["type"] == P.MsgType.WELCOME


def test_error_messages_do_not_name_the_users_home(monkeypatch: pytest.MonkeyPatch):
    from ptserver.server import scrub_paths

    home = str(Path.home())
    assert home not in scrub_paths(f"no file {home}{'/'}x.json")
    assert scrub_paths(f"cannot read {Path.home() / 'a' / 'b.msgpack'}").startswith(
        "cannot read ~"
    )
    assert scrub_paths("nothing to hide") == "nothing to hide"


def test_the_server_gets_a_pooltool_config_of_its_own(
    monkeypatch: pytest.MonkeyPatch, tmp_path: Path
):
    """E2.2: never the shared ~/.config/pooltool; a folder the caller chose wins"""
    from ptserver import server as S

    monkeypatch.setenv("LOCALAPPDATA", str(tmp_path))
    monkeypatch.setenv("XDG_DATA_HOME", str(tmp_path))
    monkeypatch.delenv(S.CONFIG_DIR_ENV, raising=False)
    chosen = S.isolate_pooltool_config()
    assert Path(chosen) == tmp_path / "pooltool_unreal" / "pooltool_config"
    assert ".config" not in Path(chosen).parts
    monkeypatch.setenv(S.CONFIG_DIR_ENV, "")  # empty counts as unset
    assert Path(S.isolate_pooltool_config()) == Path(chosen)
    monkeypatch.setenv(S.CONFIG_DIR_ENV, str(tmp_path / "mine"))
    assert S.isolate_pooltool_config() == str(tmp_path / "mine")


def test_python_m_ptserver_isolates_pooltools_config(tmp_path: Path):
    """The packaged game's interpreter runs no sitecustomize: main() sets the folder
    before pooltool is imported, and an empty POOLTOOL_CONFIG_DIR is not the cwd"""
    import os

    env = {
        **os.environ,
        "PYTHONNOUSERSITE": "1",
        "PYTHONPATH": str(REPO),
        "LOCALAPPDATA": str(tmp_path / "local"),
        "XDG_DATA_HOME": str(tmp_path / "local"),
        "POOLTOOL_CONFIG_DIR": "",
    }
    code = (
        "import sys\n"
        "from ptserver import server\n"
        "server.limit_blas_threads()\n"
        "server.isolate_pooltool_config()\n"
        "import pooltool.config.paths as paths\n"
        "print(paths.CONFIG_DIR)\n"
    )
    work = tmp_path / "cwd"
    work.mkdir()
    done = subprocess.run(
        [sys.executable, "-c", code],
        cwd=work,
        env=env,
        capture_output=True,
        text=True,
        timeout=300,
        check=False,
    )
    assert done.returncode == 0, done.stderr
    assert (
        Path(done.stdout.strip())
        == tmp_path / "local" / "pooltool_unreal" / "pooltool_config"
    )
    assert not (work / "physics").exists()


def test_ready_follows_the_warm_up():
    release = threading.Event()
    with serve_in_background(
        P.Mode.GAME, warmup=lambda: release.wait(TIMEOUT), install=False
    ) as bg:
        with connect(bg.url) as ws:
            assert _hello(ws)["ready"] is False
            release.set()
            assert _receive(ws) == {"type": P.MsgType.READY}
        with connect(bg.url) as ws:
            assert _hello(ws)["ready"] is True


def test_trajectory_round_trip(simulated: pt.System):
    data = encode_shot(simulated, dt=0.01)
    shot = decode_shot(data)
    assert shot.version == 1
    assert shot.dt == pytest.approx(0.01)
    assert list(shot.balls) == list(simulated.balls)

    reference = pt.continuize(simulated, dt=0.01)
    for ball_id, track in shot.balls.items():
        rvws, _, ts = reference.balls[ball_id].history_cts.vectorize()
        assert track.samples.dtype == np.float32
        assert track.samples.shape[1] == FLOATS_PER_SAMPLE
        # A pocketed ball (or one that left the table) carries A3's render tail from
        # its event on, so only the motion before that matches plain continuize
        if track.flags:
            exit_time = min(
                event.time
                for event in simulated.events
                if ball_id in event.ids
                and event.event_type
                in (EventType.BALL_POCKET, EventType.BALL_OFF_TABLE)
            )
            count = int(np.count_nonzero(ts < exit_time))
            assert 0 < count < track.samples.shape[0]
        else:
            count = len(ts)
            assert track.samples.shape[0] == count
        np.testing.assert_allclose(track.samples[:count, 0], ts[:count], atol=1e-6)
        np.testing.assert_allclose(
            track.samples[:count, 1:4], rvws[:count, 0, :], atol=1e-6
        )
        assert np.all(np.diff(track.samples[:, 0]) >= 0)
        quats = track.samples[:, 4:8]
        np.testing.assert_allclose(quats[0], [1, 0, 0, 0])
        np.testing.assert_allclose(np.linalg.norm(quats, axis=1), 1, atol=1e-5)
        assert track.flags & ~(BallFlag.POCKETED | BallFlag.LEFT_TABLE) == 0

    moved = [
        b
        for b in shot.balls.values()
        if not np.allclose(b.samples[0, 4:], b.samples[-1, 4:])
    ]
    assert moved, "a simulated shot rotates at least one ball"

    with pytest.raises(ValueError):
        decode_shot(b"XXXX" + data[4:])
    with pytest.raises(ValueError):
        decode_shot(data[:-4])


def test_rotation_matches_pooltools_renderer(simulated: pt.System):
    """The same quaternions as Panda3D's playback, so both front ends spin alike"""
    pytest.importorskip("panda3d")
    from pooltool.ani.utils import as_quaternion

    for ball in simulated.balls.values():
        rvws, _, ts = pt.continuize(simulated).balls[ball.id].history_cts.vectorize()
        np.testing.assert_allclose(
            integrate_rotation(rvws[:, 2, :], ts), as_quaternion(rvws[:, 2, :], ts)
        )


def test_shot_with_binary_through_the_server(simulated: pt.System):
    """A handler answers with a JSON header and the trajectory right behind it"""

    async def shoot(conn: Connection, msg: Message) -> None:
        header = shot_header(simulated, dt=0.01, index=0)
        await conn.reply(
            msg, P.make(P.MsgType.SHOT, **header), [encode_shot(simulated)]
        )

    with serve_in_background(P.Mode.GAME, install=False) as bg:
        bg.server.register(P.MsgType.SHOOT, shoot)
        with connect(bg.url) as ws:
            _hello(ws)
            _send(ws, P.make(P.MsgType.SHOOT, id=2, V0=2.0, phi=90.0))
            header = _receive(ws)
            blob = ws.recv(timeout=TIMEOUT)

    assert header["type"] == P.MsgType.SHOT
    assert header["re"] == 2
    assert header["binary_follows"] == 1
    assert header["duration"] == pytest.approx(simulated.t)
    assert len(header["events"]) == len(simulated.events)
    assert {"time", "type", "agents"} <= header["events"][0].keys()
    assert isinstance(blob, bytes)
    assert list(decode_shot(blob).balls) == list(simulated.balls)


def test_server_request_with_an_answer_in_parts():
    """Python asks, Unreal answers in two parts (``more``), as frame export will"""
    received: list[tuple[int, int]] = []

    with (
        serve_in_background(P.Mode.EXPORT, install=False) as bg,
        connect(bg.url) as ws,
    ):
        _hello(ws, mode=P.Mode.EXPORT)
        conn = bg.wait_for_client(TIMEOUT)

        async def ask() -> None:
            request = P.make(P.MsgType.RENDER_FRAMES, width=4, height=2)
            async for part in conn.request_parts(request, timeout=TIMEOUT):
                for blob in part.binaries:
                    index, pixels = decode_image(blob)
                    received.append((index, pixels.shape[2]))

        task = asyncio.run_coroutine_threadsafe(ask(), bg.loop)
        request = _receive(ws)
        assert request["type"] == P.MsgType.RENDER_FRAMES
        image = np.zeros((2, 4, 3), dtype=np.uint8)
        for index, more in ((0, True), (1, False)):
            header = P.make(
                P.MsgType.FRAMES, re=request["id"], more=more, binary_follows=1
            )
            ws.send(P.encode(header))
            ws.send(encode_image(image, index))
        task.result(TIMEOUT)

    assert received == [(0, 3), (1, 3)]


def test_python_m_ptserver_prints_the_port():
    proc = subprocess.Popen(
        [sys.executable, "-m", "ptserver", "--once", "--no-warmup"],
        cwd=REPO,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    try:
        assert proc.stdout is not None
        line = proc.stdout.readline().strip()
        assert line.startswith(P.PORT_LINE_PREFIX), line
        port = int(line.removeprefix(P.PORT_LINE_PREFIX))
        with connect(f"ws://127.0.0.1:{port}") as ws:
            assert _hello(ws)["type"] == P.MsgType.WELCOME
        assert proc.wait(timeout=30) == 0
        assert proc.stdout.read() == ""
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.communicate()


def test_image_frame_round_trip():
    gray = np.arange(12, dtype=np.uint8).reshape(3, 4)
    index, pixels = decode_image(encode_image(gray, 7))
    assert index == 7
    assert pixels.shape == (3, 4, 1)
    np.testing.assert_array_equal(pixels[:, :, 0], gray)


def test_unreal_command_line():
    command = unreal_command(
        "ws://127.0.0.1:5000", P.Mode.VIEWER, executable="PoolToolUE.exe", project=""
    )
    assert command == [
        "PoolToolUE.exe",
        "-PtServer=ws://127.0.0.1:5000",
        "-PtMode=viewer",
    ]


def test_unreal_command_line_export_is_offscreen():
    command = unreal_command(
        "ws://127.0.0.1:5000",
        P.Mode.EXPORT,
        executable="PoolToolUE.exe",
        project="",
        extra_args=["-nosplash", "-ResX=640"],
    )
    assert command == [
        "PoolToolUE.exe",
        "-PtServer=ws://127.0.0.1:5000",
        "-PtMode=export",
        "-nosplash",
        "-ResX=640",
        "-RenderOffscreen",
        "-unattended",
        "-NoSound",
    ]
    # A Python stand-in for Unreal gets only what it was given.
    script = unreal_command(
        "ws://127.0.0.1:5000", P.Mode.EXPORT, executable="fake.py", project=""
    )
    assert script[-2:] == ["-PtServer=ws://127.0.0.1:5000", "-PtMode=export"]


def test_messages_are_compact_json():
    text = P.encode(P.make(P.MsgType.STATE, balls={}))
    assert json.loads(text) == {"type": "state", "balls": {}}
    with pytest.raises(ValueError):
        P.encode({"type": "state", "x": float("nan")})
