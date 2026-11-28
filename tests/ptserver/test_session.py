"""Package A6: shot history, replay, persistence, resume, error handling, shutdown

Most tests run the server in this process on a background thread (so a test can make
``simulate`` or the rules fail) and talk to it with websockets' synchronous client, the
way Unreal will. The kill-and-resume and shutdown tests start ``python -m ptserver`` as a
real subprocess. Every test keeps its sessions in its own temporary folder.
"""

from __future__ import annotations

import json
import math
import os
import shutil
import signal
import subprocess
import sys
import time
from collections.abc import Iterator
from contextlib import contextmanager
from pathlib import Path
from typing import Any

import pytest
from websockets.exceptions import ConnectionClosed
from websockets.sync.client import ClientConnection, connect

from pooltool.system.datatypes import MultiSystem
from ptserver import protocol as P
from ptserver import session as S
from ptserver.game import Match
from ptserver.server import BackgroundServer, serve_in_background
from ptserver.trajectory import decode_shot

TIMEOUT = 120.0
"""Seconds to wait for one message; a fresh tree compiles numba on the first shot."""

REPO = Path(__file__).resolve().parents[2]


# ---------------------------------------------------------------- the client


class Client:
    """A test stand-in for Unreal: numbered requests, answers matched by ``re``"""

    def __init__(self, ws: ClientConnection) -> None:
        self.ws = ws
        self._next_id = 1

    def send(self, message_type: str, **fields: Any) -> int:
        request_id = self._next_id
        self._next_id += 1
        self.ws.send(P.encode(P.make(message_type, id=request_id, **fields)))
        return request_id

    def receive(self) -> dict[str, Any]:
        frame = self.ws.recv(timeout=TIMEOUT)
        assert isinstance(frame, str), "expected a JSON message"
        return P.decode(frame)

    def request(self, message_type: str, **fields: Any) -> dict[str, Any]:
        request_id = self.send(message_type, **fields)
        answer = self.receive()
        assert answer.get("re") == request_id, answer
        return answer

    def hello(self, **fields: Any) -> dict[str, Any]:
        return self.request(P.MsgType.HELLO, protocol=1, mode=P.Mode.GAME, **fields)

    def new_game(self, game_type: str = "EIGHTBALL", **fields: Any) -> dict[str, Any]:
        state = self.request(P.MsgType.NEW_GAME, game_type=game_type, **fields)
        assert state["type"] == P.MsgType.STATE, state
        return state

    def shoot(self, **stroke: Any) -> tuple[dict[str, Any], bytes, dict[str, Any]]:
        """``shoot``; returns the ``shot`` header, its frame and the ``state`` after"""
        stroke = {"theta": 0.0, "a": 0.0, "b": 0.0, **stroke}
        header = self.request(P.MsgType.SHOOT, **stroke)
        assert header["type"] == P.MsgType.SHOT, header
        frame = self.ws.recv(timeout=TIMEOUT)
        assert isinstance(frame, bytes)
        state = self.receive()
        assert state["type"] == P.MsgType.STATE and "re" not in state, state
        return header, frame, state

    def replay(self, index: int) -> tuple[dict[str, Any], bytes]:
        header = self.request(P.MsgType.REPLAY, shot_index=index)
        assert header["type"] == P.MsgType.SHOT, header
        frame = self.ws.recv(timeout=TIMEOUT)
        assert isinstance(frame, bytes)
        return header, frame

    def error(self, message_type: str, **fields: Any) -> str:
        """Send a request that must fail; return the error code"""
        answer = self.request(message_type, **fields)
        assert answer["type"] == P.MsgType.ERROR, answer
        assert answer["message"]
        return answer["code"]


@contextmanager
def connected(url: str) -> Iterator[Client]:
    with connect(url, max_size=P.MAX_MESSAGE_BYTES, compression=None) as ws:
        yield Client(ws)


@pytest.fixture(autouse=True)
def sessions(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> Path:
    """A session folder of this test's own"""
    folder = tmp_path / "sessions"
    monkeypatch.setenv(S.SESSION_DIR_ENV, str(folder))
    return folder


@pytest.fixture
def background() -> Iterator[BackgroundServer]:
    with serve_in_background(P.Mode.GAME) as bg:
        yield bg


@pytest.fixture
def client(background: BackgroundServer) -> Iterator[Client]:
    with connected(background.url) as c:
        c.hello()
        yield c


# ------------------------------------------------------------------- helpers


def pos_of(state: dict[str, Any], ball_id: str) -> tuple[float, float]:
    ball = next(ball for ball in state["balls"] if ball["id"] == ball_id)
    return ball["pos"][0], ball["pos"][1]


def phi_to(state: dict[str, Any], src: str, dst: str) -> float:
    (x0, y0), (x1, y1) = pos_of(state, src), pos_of(state, dst)
    return math.degrees(math.atan2(y1 - y0, x1 - x0)) % 360


def break_shot(state: dict[str, Any], V0: float = 3.0) -> dict[str, Any]:
    """A stroke from the cue ball straight at the head ball of the rack"""
    head = max(
        (b for b in state["balls"] if b["id"] != "cue"), key=lambda b: -b["pos"][1]
    )
    return {"V0": V0, "phi": phi_to(state, "cue", head["id"])}


def drift(state: dict[str, Any]) -> dict[str, Any]:
    """A stroke that moves the cue ball a little in a direction nothing is in"""
    cx, cy = pos_of(state, "cue")
    others = [pos_of(state, b["id"]) for b in state["balls"] if b["id"] != "cue"]
    for degrees in range(0, 360, 5):
        ux, uy = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
        ex, ey = cx + 0.25 * ux, cy + 0.25 * uy
        if not (0.1 < ex < 0.8 and 0.1 < ey < 1.6):
            continue
        if all(math.hypot(ex - ox, ey - oy) > 0.2 for ox, oy in others):
            return {"V0": 0.1, "phi": float(degrees)}
    raise AssertionError("no clear direction")


def without(msg: dict[str, Any], *keys: str) -> dict[str, Any]:
    return {k: v for k, v in msg.items() if k not in keys}


def comparable(state: dict[str, Any]) -> dict[str, Any]:
    """A ``state`` minus what legitimately differs between two sessions"""
    return without(state, "re", "log", "session", "resumed")


def shoot_on(
    client: Client, state: dict[str, Any], stroke: dict[str, Any] | None = None
) -> tuple[dict[str, Any], bytes, dict[str, Any]]:
    """Shoot from ``state`` (a drift by default), calling the shot first if the rules
    want that"""
    if state["call_shot"]:
        ack = client.request(
            P.MsgType.CALL_SHOT, ball=state["legal_targets"][0], pocket="lt"
        )
        assert ack["ok"] is True, ack
    return client.shoot(**(stroke or drift(state)))


def play_three(client: Client) -> dict[str, Any]:
    """New game, a placement, a break and a drift; returns what a resume must restore"""
    state = client.new_game("EIGHTBALL", enforce_rules=True)
    session = state["session"]
    table = state["table"]
    R = state["ball_radius"]
    spot = [table["w"] / 2 + 0.05, 0.2 * table["l"]]
    ack = client.request(P.MsgType.PLACE_CUE_BALL, ball=None, pos=spot)
    assert ack["ok"] is True, ack
    placed = {
        **state,
        "balls": [
            {**b, "pos": ack["pos"]} if b["id"] == "cue" else b for b in state["balls"]
        ],
    }
    assert ack["pos"] == pytest.approx([*spot, R])
    shots = []
    last = placed
    for stroke in (break_shot(placed), None):
        shots.append(shoot_on(client, last, stroke))
        last = shots[-1][2]
    return {"session": session, "shots": shots, "state": last}


# ------------------------------------------------------- history and replay


def test_new_game_names_its_session_and_writes_it(client: Client, sessions: Path):
    state = client.new_game("NINEBALL")
    session = state["session"]
    assert S.check_session_id(session) == session
    folder = sessions / session
    assert (folder / S.SESSION_FILE).is_file()
    assert (folder / S.INITIAL_FILE).is_file()
    document = json.loads((folder / S.SESSION_FILE).read_text(encoding="utf-8"))
    assert document["game"]["game_type"] == "NINEBALL"
    assert document["strokes"] == [] and document["ops"] == []
    # Another game is another session; the first stays on disk.
    assert client.new_game("SNOOKER")["session"] != session
    assert [e["id"] for e in S.list_sessions(sessions)] == [
        e["id"] for e in sorted(S.list_sessions(sessions), key=lambda e: -e["updated"])
    ]
    assert {e["game_type"] for e in S.list_sessions(sessions)} == {
        "NINEBALL",
        "SNOOKER",
    }


def test_welcome_tells_the_session(background: BackgroundServer):
    with connected(background.url) as c:
        assert c.hello()["session"] is None
        session = c.new_game()["session"]
    with connected(background.url) as c:
        welcome = c.hello()
    assert welcome["session"] == session and welcome["resumed"] is False


def test_history_replay_and_files(
    client: Client, background: BackgroundServer, sessions: Path
):
    played = play_three(client)
    shots = played["shots"]
    session = played["session"]
    assert [h["index"] for h, _, _ in shots] == [0, 1]

    # Every shot is replayed with the frame and header it first had.
    for index, (header, frame, _) in enumerate(shots):
        again, again_frame = client.replay(index)
        assert again["replay"] is True
        assert again["index"] == index
        assert without(again, "re", "replay") == without(header, "re", "replay")
        assert again_frame == frame
        assert decode_shot(again_frame).balls
    # A replay is answered alone: the next answer belongs to the next request.
    assert client.replay(0)[0]["index"] == 0

    # Out of range or ill-typed: an error, and the game goes on.
    assert client.error(P.MsgType.REPLAY, shot_index=2) == "not_found"
    assert client.error(P.MsgType.REPLAY, shot_index=-1) == "not_found"
    assert client.error(P.MsgType.REPLAY, shot_index="0") == "invalid_field"
    assert client.error(P.MsgType.REPLAY) == "invalid_field"
    assert client.error(P.MsgType.REPLAY, shot_index=True) == "invalid_field"

    # The history as pooltool's own MultiSystem, in memory and from the files.
    match = background.server.state["game"]
    history = S.history(match)
    assert isinstance(history, MultiSystem) and len(history) == 2
    folder = sessions / session
    assert sorted(p.name for p in folder.iterdir()) == [
        "initial.msgpack",
        "session.json",
        "shot_00000.msgpack",
        "shot_00001.msgpack",
    ]
    saved = S.load_history(sessions, session)
    assert len(saved) == 2
    for mine, theirs in zip(history, saved, strict=True):
        for ball_id, ball in mine.balls.items():
            assert theirs.balls[ball_id].state.rvw == pytest.approx(ball.state.rvw)


def test_replay_without_a_game_is_not_allowed(client: Client):
    assert client.error(P.MsgType.REPLAY, shot_index=0) == "not_allowed"


# ------------------------------------------------------------------- resume


def test_resume_in_a_fresh_server_continues_the_same_game(
    sessions: Path, tmp_path: Path, monkeypatch: pytest.MonkeyPatch
):
    """A second server (no memory of the game) resumes from the folder alone, and plays
    on exactly as the first would have"""
    with serve_in_background(P.Mode.GAME) as first, connected(first.url) as a:
        a.hello()
        played = play_three(a)
        session = played["session"]
        # The folder as it stands now is what a crash here would leave behind.
        frozen = tmp_path / "frozen"
        shutil.copytree(sessions, frozen)
        continuation = drift(played["state"])
        original = shoot_on(a, played["state"], continuation)

    monkeypatch.setenv(S.SESSION_DIR_ENV, str(frozen))
    with serve_in_background(P.Mode.GAME) as second, connected(second.url) as b:
        welcome = b.hello(session=session)
        assert welcome["session"] == session and welcome["resumed"] is True
        assert welcome["table"] is not None and welcome["ball_radius"] is not None
        state = b.receive()
        assert state["type"] == P.MsgType.STATE and "re" not in state
        assert state["resumed"] is True and state["session"] == session
        assert state["table"] is not None
        assert state["log"] == []
        # The position, scores, turn and every constraint are as they were.
        assert comparable(state) == comparable(
            {**played["state"], "table": state["table"]}
        )
        # History survives: shot 0 replays with the bytes it had.
        header, frame = b.replay(0)
        assert frame == played["shots"][0][1]
        assert without(header, "re", "replay") == without(
            played["shots"][0][0], "re", "replay"
        )
        # And play goes on as it would have.
        resumed = shoot_on(b, state, continuation)
        assert resumed[1] == original[1]
        assert without(resumed[0], "re") == without(original[0], "re")
        assert comparable(resumed[2]) == comparable(original[2])
        assert resumed[2]["shot_number"] == 3


def test_a_placement_before_the_first_shot_survives(sessions: Path):
    with serve_in_background(P.Mode.GAME) as first, connected(first.url) as a:
        a.hello()
        state = a.new_game("EIGHTBALL", enforce_rules=True)
        table = state["table"]
        # Every placement is journaled in its order; the last one is where the ball is.
        for x in (0.4, 0.5):
            ack = a.request(P.MsgType.PLACE_CUE_BALL, pos=[x, 0.3 * table["l"] - 0.1])
            assert ack["ok"] is True
        session = state["session"]
    document = json.loads(
        (sessions / session / S.SESSION_FILE).read_text(encoding="utf-8")
    )
    assert [op["pos"] for op in document["ops"]] == [
        [0.4, 0.3 * table["l"] - 0.1],
        [0.5, 0.3 * table["l"] - 0.1],
    ]
    with serve_in_background(P.Mode.GAME) as second, connected(second.url) as b:
        b.hello(session=session)
        resumed = b.receive()
        assert pos_of(resumed, "cue") == pytest.approx((0.5, 0.3 * table["l"] - 0.1))
        assert resumed["shot_number"] == 0


def test_a_rejected_placement_is_not_journaled(client: Client, sessions: Path):
    state = client.new_game("EIGHTBALL", enforce_rules=True)
    ack = client.request(
        P.MsgType.PLACE_CUE_BALL, pos=[0.5, 1.2]
    )  # past the head string
    assert ack["ok"] is False
    document = json.loads(
        (sessions / state["session"] / S.SESSION_FILE).read_text(encoding="utf-8")
    )
    assert document["ops"] == []


def test_calls_replace_each_other_in_the_journal_placements_do_not():
    session = S.Session(id="x", game={})
    session.note_call(0, "1", "lt")
    session.note_call(0, "2", "rb")
    session.note_call(1, "3", "lt")
    session.note_place(0, "cue", [0.1, 0.2])
    session.note_place(0, "cue", [0.3, 0.4])
    assert session.ops == [
        {"op": "call", "shot": 0, "ball": "2", "pocket": "rb"},
        {"op": "call", "shot": 1, "ball": "3", "pocket": "lt"},
        {"op": "place", "shot": 0, "ball": "cue", "pos": [0.1, 0.2]},
        {"op": "place", "shot": 0, "ball": "cue", "pos": [0.3, 0.4]},
    ]


def test_placements_of_two_balls_onto_each_others_spots_resume(sessions: Path):
    """E2.3: ball 2 leaves C, ball 1 takes C, ball 2 moves again. Replaying only the last
    placement of each ball would put ball 1 onto C while ball 2 is still there."""
    with serve_in_background(P.Mode.GAME) as first, connected(first.url) as a:
        a.hello()
        state = a.new_game("NINEBALL", enforce_rules=False)
        session = state["session"]
        one, two = pos_of(state, "1"), pos_of(state, "2")
        table = state["table"]
        free = (table["w"] / 2, table["l"] * 0.2)
        other = (table["w"] / 2, table["l"] * 0.3)
        for ball, pos in (("2", free), ("1", two), ("2", other)):
            ack = a.request(P.MsgType.PLACE_CUE_BALL, ball=ball, pos=list(pos))
            assert ack["ok"] is True, (ball, pos, ack)
        assert one != two
    with serve_in_background(P.Mode.GAME) as second, connected(second.url) as b:
        welcome = b.hello(session=session)
        assert welcome["resumed"] is True
        resumed = b.receive()
        assert resumed["type"] == P.MsgType.STATE
        assert pos_of(resumed, "1") == pytest.approx(two)
        assert pos_of(resumed, "2") == pytest.approx(other)


def test_a_shot_file_the_journal_does_not_know_is_written_again(sessions: Path):
    """E2.4: a shot file written before session.json failed to update; the resumed game
    plays that shot again, differently, and the file must follow the journal."""
    with serve_in_background(P.Mode.GAME) as first, connected(first.url) as a:
        a.hello()
        played = play_three(a)
        session = played["session"]
    folder = sessions / session
    document = json.loads((folder / S.SESSION_FILE).read_text(encoding="utf-8"))
    # As if shot 1's file was written and session.json still named one stroke.
    assert len(document["strokes"]) == 2
    document["strokes"] = document["strokes"][:1]
    (folder / S.SESSION_FILE).write_text(json.dumps(document), encoding="utf-8")
    stale = (folder / "shot_00001.msgpack").read_bytes()
    with serve_in_background(P.Mode.GAME) as second, connected(second.url) as b:
        b.hello(session=session)
        state = b.receive()
        assert state["shot_number"] == 1
        shoot_on(b, state, {"V0": 1.0, "phi": 12.0})
    assert (folder / "shot_00001.msgpack").read_bytes() != stale
    assert len(S.load_history(sessions, session)) == 2


def test_a_shot_cut_off_by_its_connection_finishes_before_anyone_reads_the_game(
    background: BackgroundServer, sessions: Path, monkeypatch: pytest.MonkeyPatch
):
    """E2.5: the simulation thread cannot be stopped; the game lock waits for it, and
    the shot is saved, so a client that comes back sees the game after the shot."""
    original = Match.play

    def slow_play(self: Match, stroke: Any) -> Any:
        time.sleep(0.5)  # long enough for the connection to close meanwhile
        return original(self, stroke)

    monkeypatch.setattr(Match, "play", slow_play)
    with connected(background.url) as a:
        a.hello()
        state = a.new_game("THREECUSHION")
        session = state["session"]
        a.send(P.MsgType.SHOOT, **drift_any(state), theta=0.0, a=0.0, b=0.0)
        time.sleep(0.1)  # the server has started the simulation
    with connected(background.url) as b:
        welcome = b.hello(session=session)
        assert welcome["resumed"] is True
        resumed = b.receive()
        assert resumed["shot_number"] == 1
    document = json.loads(
        (sessions / session / S.SESSION_FILE).read_text(encoding="utf-8")
    )
    assert len(document["strokes"]) == 1
    assert (sessions / session / "shot_00000.msgpack").is_file()


def drift_any(state: dict[str, Any]) -> dict[str, Any]:
    """A slow stroke of the state's cue ball"""
    return {"V0": 0.3, "phi": 90.0, "cue_ball": state["cue_ball"]}


def test_resume_in_the_same_server_keeps_the_game(background: BackgroundServer):
    with connected(background.url) as a:
        a.hello()
        played = play_three(a)
    match = background.server.state["game"]
    with connected(background.url) as b:
        b.hello(session=played["session"])
        state = b.receive()
        assert state["resumed"] is True
    assert background.server.state["game"] is match  # nothing was rebuilt


@pytest.mark.parametrize(
    ("session", "code"),
    [
        ("../escape", "invalid_field"),
        ("a/b", "invalid_field"),
        ("", "invalid_field"),
        ("x" * 65, "invalid_field"),
        (7, "invalid_field"),
        ("20200101-000000-aaaaaa", "not_found"),
    ],
)
def test_hello_with_a_bad_session(
    background: BackgroundServer, session: object, code: str
):
    with connected(background.url) as c:
        answer = c.request(
            P.MsgType.HELLO, protocol=1, mode=P.Mode.GAME, session=session
        )
        assert answer["type"] == P.MsgType.ERROR and answer["code"] == code
        # The connection is still open and can say hello properly.
        assert c.hello()["type"] == P.MsgType.WELCOME


def test_a_damaged_session_answers_internal(
    background: BackgroundServer, sessions: Path
):
    with connected(background.url) as a:
        a.hello()
        session = a.new_game()["session"]
    path = sessions / session / S.SESSION_FILE
    document = json.loads(path.read_text(encoding="utf-8"))
    cases = {
        "not json": "{ this is not json",
        "wrong format": json.dumps({**document, "format": 99}),
        "other id": json.dumps({**document, "id": "someone-else"}),
        "missing keys": json.dumps({"format": S.FORMAT, "id": session}),
        "unplayable": json.dumps(
            {**document, "strokes": [{"V0": 1.0}], "game": {**document["game"]}}
        ),
    }
    # A server with a different game running, so a resume must read the folder.
    with serve_in_background(P.Mode.GAME) as other:
        for name, text in cases.items():
            path.write_text(text, encoding="utf-8")
            with connected(other.url) as c:
                answer = c.request(
                    P.MsgType.HELLO, protocol=1, mode=P.Mode.GAME, session=session
                )
                assert answer["type"] == P.MsgType.ERROR, name
                assert answer["code"] == "internal", name
                assert session in answer["message"]
                assert c.hello()["type"] == P.MsgType.WELCOME, name
    path.unlink()
    with serve_in_background(P.Mode.GAME) as other, connected(other.url) as c:
        answer = c.request(
            P.MsgType.HELLO, protocol=1, mode=P.Mode.GAME, session=session
        )
        assert answer["code"] == "not_found"


def test_hello_with_a_wrong_protocol_still_fails_as_before(
    background: BackgroundServer,
):
    with connected(background.url) as c:
        answer = c.request(P.MsgType.HELLO, protocol=2, mode=P.Mode.GAME, session="x")
        assert answer["code"] == "protocol_mismatch"
        with pytest.raises(ConnectionClosed):
            c.receive()


# -------------------------------------------------------- kill and restart


class ServerProcess:
    """``python -m ptserver`` in a subprocess, as Unreal starts it"""

    def __init__(self, sessions: Path, *extra: str, module: str = "ptserver") -> None:
        self.log = sessions.parent / f"server-{time.time_ns()}.log"
        flags = subprocess.CREATE_NEW_PROCESS_GROUP if sys.platform == "win32" else 0
        self.proc = subprocess.Popen(
            [sys.executable, "-m", module, "--no-warmup", "--log-file", str(self.log)]
            + list(extra),
            cwd=REPO,
            env={**os.environ, S.SESSION_DIR_ENV: str(sessions)},
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            creationflags=flags,
        )
        assert self.proc.stdout is not None
        line = self.proc.stdout.readline().strip()
        assert line.startswith(P.PORT_LINE_PREFIX), line
        self.url = f"ws://127.0.0.1:{line.removeprefix(P.PORT_LINE_PREFIX)}"

    def kill(self) -> None:
        self.proc.kill()
        self.proc.wait(timeout=30)

    def close(self) -> None:
        if self.proc.poll() is None:
            self.proc.kill()
        self.proc.communicate()

    def logged(self) -> str:
        return self.log.read_text(encoding="utf-8") if self.log.exists() else ""


@pytest.fixture
def make_server(sessions: Path) -> Iterator[Any]:
    started: list[ServerProcess] = []

    def make(*extra: str, **kwargs: Any) -> ServerProcess:
        server = ServerProcess(sessions, *extra, **kwargs)
        started.append(server)
        return server

    yield make
    for server in started:
        server.close()


def test_kill_and_restart_and_resume(make_server: Any, sessions: Path):
    first = make_server()
    with connected(first.url) as a:
        a.hello()
        played = play_three(a)
        session = played["session"]
    first.kill()  # no goodbye: the process is gone

    second = make_server()
    with connected(second.url) as b:
        welcome = b.hello(session=session)
        assert welcome["resumed"] is True and welcome["session"] == session
        state = b.receive()
        assert comparable(state) == comparable(
            {**played["state"], "table": state["table"]}
        )
        assert state["table"] == welcome["table"]
        for index, (header, frame, _) in enumerate(played["shots"]):
            again, again_frame = b.replay(index)
            assert again_frame == frame
            assert again["result"] == header["result"]
        header, frame, after = shoot_on(b, state)
        assert header["index"] == 2 and after["shot_number"] == 3
    assert "resumed session" in second.logged()
    assert "differs from its file" not in second.logged()

    # The third shot is on disk too: a third server resumes after it.
    third = make_server()
    with connected(third.url) as c:
        c.hello(session=session)
        assert c.receive()["shot_number"] == 3


def test_session_dir_from_the_command_line(make_server: Any, tmp_path: Path):
    chosen = tmp_path / "chosen"
    server = make_server("--session-dir", str(chosen))
    with connected(server.url) as c:
        c.hello()
        session = c.new_game("NINEBALL")["session"]
    assert (chosen / session / S.SESSION_FILE).is_file()


def test_no_session_dir_means_no_files(make_server: Any, tmp_path: Path):
    server = make_server("--session-dir", "")
    with connected(server.url) as c:
        c.hello()
        state = c.new_game("NINEBALL")
        assert c.shoot(**break_shot(state))[0]["index"] == 0
    assert not (tmp_path / "sessions").exists()


# ----------------------------------------------------------- error handling


def raw(url: str) -> ClientConnection:
    return connect(url, max_size=P.MAX_MESSAGE_BYTES, compression=None)


def next_json(ws: ClientConnection) -> dict[str, Any]:
    frame = ws.recv(timeout=TIMEOUT)
    assert isinstance(frame, str)
    return json.loads(frame)


def test_malformed_input_is_answered_and_the_server_keeps_running(
    background: BackgroundServer,
):
    with raw(background.url) as ws:
        for bad in (
            "this is not json",
            "[1, 2, 3]",
            "42",
            "null",
            "{}",
            '{"type": 7}',
            '{"type": ""}',
            '{"type": "hello", "id": -1}',
            '{"type": "hello", "id": "one"}',
            '{"type": "hello", "binary_follows": 1.5}',
            "äö",
        ):
            ws.send(bad)
            answer = next_json(ws)
            assert answer["type"] == "error", bad
            assert answer["code"] == "bad_message", bad
            assert answer["message"]
        ws.send(b"\x00\x01\x02")  # binary with no header announcing it
        assert next_json(ws)["code"] == "bad_message"
        # The same connection still works.
        ws.send(P.encode({"type": "hello", "id": 1, "protocol": 1, "mode": "game"}))
        assert next_json(ws)["type"] == "welcome"
    # And so does a new one.
    with connected(background.url) as c:
        assert c.hello()["type"] == P.MsgType.WELCOME


def test_unknown_and_out_of_order_messages(background: BackgroundServer):
    with connected(background.url) as c:
        # Before hello everything but hello is not allowed, even an unknown type.
        assert c.error(P.MsgType.NEW_GAME, game_type="EIGHTBALL") == "not_allowed"
        assert c.error(P.MsgType.SHOOT, V0=1.0) == "not_allowed"
        assert c.error(P.MsgType.REPLAY, shot_index=0) == "not_allowed"
        assert c.error("telepathy") == "not_allowed"
        c.hello()
        assert c.error("telepathy") == "unknown_type"
        assert c.error(P.MsgType.SHOW) == "unknown_type"  # Python's own message type
        assert c.error(P.MsgType.HELLO, protocol=1, mode="game") == "not_allowed"
        # In order, but too early.
        assert c.error(P.MsgType.SHOOT, V0=1, phi=0, theta=0, a=0, b=0) == "not_allowed"
        assert c.error(P.MsgType.PLACE_CUE_BALL, pos=[0.5, 0.5]) == "not_allowed"
        assert c.error(P.MsgType.CALL_SHOT, ball="1", pocket="lt") == "not_allowed"
        assert c.error(P.MsgType.REPLAY, shot_index=0) == "not_allowed"
        # An error event from Unreal and an answer nobody waits for are only logged.
        c.ws.send(P.encode(P.make(P.MsgType.ERROR, code="internal", message="x")))
        c.ws.send(P.encode(P.make(P.MsgType.ACK, re=99)))
        state = c.new_game("EIGHTBALL")
        assert state["type"] == P.MsgType.STATE
        # Fields out of range.
        assert (
            c.error(P.MsgType.SHOOT, V0=-1, phi=0, theta=0, a=0, b=0) == "invalid_field"
        )
        assert (
            c.error(P.MsgType.SHOOT, V0=1, phi="x", theta=0, a=0, b=0)
            == "invalid_field"
        )
        assert (
            c.error(P.MsgType.SHOOT, V0=1, phi=0, theta=0, a=1, b=1) == "invalid_field"
        )
        assert c.error(P.MsgType.NEW_GAME, game_type="CHESS") == "invalid_field"
        assert c.error(P.MsgType.NEW_GAME) == "invalid_field"
        # None of that disturbed the game.
        assert c.shoot(**break_shot(state))[0]["index"] == 0


def test_protocol_and_mode_mismatch(background: BackgroundServer):
    with connected(background.url) as c:
        answer = c.request(P.MsgType.HELLO, protocol=2, mode="game")
        assert answer["code"] == "protocol_mismatch"
        with pytest.raises(ConnectionClosed):
            c.receive()
    with connected(background.url) as c:
        answer = c.request(P.MsgType.HELLO, protocol=1, mode="viewer")
        assert answer["code"] == "not_allowed"
        assert c.hello()["type"] == P.MsgType.WELCOME


def test_a_failing_simulation_is_an_error_and_the_game_is_untouched(
    client: Client,
    background: BackgroundServer,
    monkeypatch: pytest.MonkeyPatch,
    sessions: Path,
):
    state = client.new_game("EIGHTBALL", enforce_rules=True)
    stroke = break_shot(state)
    import ptserver.game as game

    real = game.simulate
    calls = []

    def broken(*args: Any, **kwargs: Any):
        calls.append(1)
        raise RuntimeError("the physics blew up")

    monkeypatch.setattr(game, "simulate", broken)
    answer = client.request(P.MsgType.SHOOT, theta=0.0, a=0.0, b=0.0, **stroke)
    assert answer["type"] == P.MsgType.ERROR and answer["code"] == "internal"
    assert "the physics blew up" in answer["message"] and answer["re"]
    assert calls
    monkeypatch.setattr(game, "simulate", real)

    match = background.server.state["game"]
    assert len(match.shots) == 0 and not match.game_over
    assert (sessions / state["session"] / "shot_00000.msgpack").exists() is False
    # The very same shot can be sent again, and is shot 0.
    header, _, after = client.shoot(**stroke)
    assert header["index"] == 0 and after["shot_number"] == 1


def test_a_failing_ruleset_puts_the_game_back(
    client: Client,
    background: BackgroundServer,
    sessions: Path,
    monkeypatch: pytest.MonkeyPatch,
):
    state = client.new_game("EIGHTBALL", enforce_rules=True)
    stroke = break_shot(state)
    match: Match = background.server.state["game"]
    ruleset = match.ruleset
    before = (ruleset.active_idx, ruleset.turn_number, ruleset.shot_number)
    real = type(ruleset).process_and_advance

    def half_done(self: Any, shot: Any) -> None:
        real(self, shot)  # the ruleset moves on ...
        self.score["Player 1"] += 100
        raise ValueError("... and then fails")

    monkeypatch.setattr(type(ruleset), "process_and_advance", half_done)
    answer = client.request(P.MsgType.SHOOT, theta=0.0, a=0.0, b=0.0, **stroke)
    assert answer["type"] == P.MsgType.ERROR and answer["code"] == "internal"
    assert "and then fails" in answer["message"]
    monkeypatch.setattr(type(ruleset), "process_and_advance", real)

    restored = background.server.state["game"].ruleset
    assert (restored.active_idx, restored.turn_number, restored.shot_number) == before
    assert restored.score["Player 1"] == 0
    assert len(match.shots) == len(match.headers) == len(match.timings) == 0
    header, _, after = client.shoot(**stroke)
    assert header["index"] == 0 and after["scores"]["Player 1"] < 100
    # The folder never saw the failed attempt.
    document = json.loads(
        (sessions / state["session"] / S.SESSION_FILE).read_text(encoding="utf-8")
    )
    assert len(document["strokes"]) == 1


def test_a_session_that_cannot_be_written_does_not_stop_the_game(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
):
    blocked = tmp_path / "a-file"
    blocked.write_text("not a folder", encoding="utf-8")
    monkeypatch.setenv(S.SESSION_DIR_ENV, str(blocked / "sessions"))
    with serve_in_background(P.Mode.GAME) as bg, connected(bg.url) as c:
        c.hello()
        state = c.new_game("NINEBALL")
        assert state["type"] == P.MsgType.STATE
        header, _, after = c.shoot(**break_shot(state))
        assert header["index"] == 0 and after["shot_number"] == 1
        assert c.replay(0)[0]["index"] == 0
        assert bg.server.state["session"].failed is True


def test_shots_are_written_before_they_are_sent(
    background: BackgroundServer, sessions: Path
):
    """When ``shot`` is on the wire, its file is on disk"""
    seen: list[int] = []
    with connected(background.url) as c:
        c.hello()
        state = c.new_game("NINEBALL")
        folder = sessions / state["session"]
        for _ in range(3):
            _, _, state = c.shoot(**break_shot(state, 0.5))
            seen.append(len(list(folder.glob("shot_?????.msgpack"))))
    assert seen == [1, 2, 3]


# ---------------------------------------------------------------- shutdown


def test_stops_cleanly_on_a_signal(make_server: Any, sessions: Path):
    server = make_server()
    with connected(server.url) as c:
        c.hello()
        state = c.new_game("NINEBALL")
        c.shoot(**break_shot(state))
        if sys.platform == "win32":
            os.kill(server.proc.pid, signal.CTRL_BREAK_EVENT)  # type: ignore[attr-defined]
        else:
            server.proc.send_signal(signal.SIGINT)
        assert server.proc.wait(timeout=60) == 0
        with pytest.raises(ConnectionClosed):
            c.ws.recv(timeout=10)  # the server closed the connection itself
    text = server.logged()
    assert "stopping" in text
    assert "Traceback" not in text
    # What was played is on disk.
    assert len(S.load_history(sessions, state["session"])) == 1
