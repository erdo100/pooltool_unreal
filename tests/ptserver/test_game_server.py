"""The game server (package A2): every game type over a real WebSocket client.

The server runs in this process on a background thread (``serve_in_background``); the
tests talk to it with websockets' synchronous client, the way Unreal will. Shots that
must come out a certain way (a miss, a scratch, a pot) are set up so that nothing in
pooltool's random rack decides them.
"""

from __future__ import annotations

import math
import os
import socket
import subprocess
import sys
import time
from collections.abc import Iterator
from contextlib import contextmanager
from pathlib import Path
from typing import Any

import numpy as np
import pytest
from websockets.sync.client import ClientConnection, connect

from pooltool.game.datatypes import GameType
from ptserver import protocol as P
from ptserver.game import HEAD_STRING, MAX_V0, Match, warm_up
from ptserver.server import (
    BackgroundServer,
    _long_paths_enabled,  # pyright: ignore[reportPrivateUsage]
    check_numba_cache_dir,
    limit_blas_threads,
    serve_in_background,
)
from ptserver.trajectory import BallFlag, decode_shot, encode_shot

TIMEOUT = 60.0
"""Seconds to wait for one message; the first shot in a fresh tree compiles numba."""

REPO = Path(__file__).resolve().parents[2]

GAME_TYPES = ("EIGHTBALL", "NINEBALL", "THREECUSHION", "SNOOKER", "SUMTOTHREE")


@contextmanager
def connected(url: str) -> Iterator[Client]:
    """A client connected with Unreal's settings: no compression, 256 MiB messages"""
    with connect(url, max_size=P.MAX_MESSAGE_BYTES, compression=None) as ws:
        yield Client(ws)


class Client:
    """A test stand-in for Unreal: numbered requests, answers matched by ``re``"""

    def __init__(self, ws: ClientConnection) -> None:
        self.ws = ws
        self._next_id = 1
        self.round_trips: list[float] = []
        """Seconds from sending each ``shoot`` to receiving its frame."""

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

    def hello(self) -> dict[str, Any]:
        welcome = self.request(P.MsgType.HELLO, protocol=1, mode=P.Mode.GAME)
        assert welcome["type"] == P.MsgType.WELCOME, welcome
        return welcome

    def new_game(self, game_type: str, **fields: Any) -> dict[str, Any]:
        state = self.request(P.MsgType.NEW_GAME, game_type=game_type, **fields)
        assert state["type"] == P.MsgType.STATE, state
        return state

    def shoot(self, **stroke: Any) -> tuple[dict[str, Any], bytes, dict[str, Any]]:
        """``shoot`` and return the ``shot`` header, its frame and the ``state``"""
        stroke = {"theta": 0.0, "a": 0.0, "b": 0.0, **stroke}
        started = time.perf_counter()
        header = self.request(P.MsgType.SHOOT, **stroke)
        assert header["type"] == P.MsgType.SHOT, header
        frame = self.ws.recv(timeout=TIMEOUT)
        self.round_trips.append(time.perf_counter() - started)
        assert isinstance(frame, bytes)
        state = self.receive()
        assert state["type"] == P.MsgType.STATE and "re" not in state, state
        return header, frame, state

    def error(self, message_type: str, **fields: Any) -> str:
        """Send a request that must fail; return the error code"""
        answer = self.request(message_type, **fields)
        assert answer["type"] == P.MsgType.ERROR, answer
        assert answer["message"]
        return answer["code"]


@pytest.fixture
def background() -> Iterator[BackgroundServer]:
    with serve_in_background(P.Mode.GAME) as bg:
        yield bg


@pytest.fixture
def client(background: BackgroundServer) -> Iterator[Client]:
    with connected(background.url) as c:
        c.hello()
        yield c


# ---------------------------------------------------------------- helpers


def balls_of(state: dict[str, Any]) -> dict[str, dict[str, Any]]:
    return {ball["id"]: ball for ball in state["balls"]}


def xy(state: dict[str, Any], ball_id: str) -> tuple[float, float]:
    x, y, _ = balls_of(state)[ball_id]["pos"]
    return x, y


def direction(src: tuple[float, float], dst: tuple[float, float]) -> float:
    """pooltool's phi from ``src`` toward ``dst``, degrees"""
    return math.degrees(math.atan2(dst[1] - src[1], dst[0] - src[0])) % 360


def clear_direction(
    state: dict[str, Any], table: dict[str, Any], ball_id: str, length: float = 0.25
) -> float:
    """A phi along which ``ball_id`` meets no ball and no cushion for ``length`` m

    A stroke of 0.1 m/s rolls about 8 cm, so it touches nothing: a miss.
    """
    R = state["ball_radius"]
    cx, cy = xy(state, ball_id)
    others = [
        ball["pos"][:2]
        for ball in state["balls"]
        if ball["id"] != ball_id and ball["on_table"]
    ]
    for step in range(0, 360, 5):
        ux, uy = math.cos(math.radians(step)), math.sin(math.radians(step))
        ex, ey = cx + length * ux, cy + length * uy
        if not (R < ex < table["w"] - R and R < ey < table["l"] - R):
            continue
        if all(_segment_gap((cx, cy), (ex, ey), o) > 2 * R + 0.01 for o in others):
            return float(step)
    raise AssertionError("no clear direction")


def _segment_gap(a: tuple[float, float], b: tuple[float, float], p: list[float]):
    ax, ay = a
    bx, by = b
    t = ((p[0] - ax) * (bx - ax) + (p[1] - ay) * (by - ay)) / (
        (bx - ax) ** 2 + (by - ay) ** 2
    )
    t = min(1.0, max(0.0, t))
    return math.hypot(p[0] - (ax + t * (bx - ax)), p[1] - (ay + t * (by - ay)))


def miss(client: Client, state: dict[str, Any], table: dict[str, Any]):
    """A stroke that touches nothing"""
    cue = state["cue_ball"]
    return client.shoot(V0=0.1, phi=clear_direction(state, table, cue), cue_ball=cue)


def moved(state: dict[str, Any], ball_id: str, pos: list[float]) -> dict[str, Any]:
    """``state`` with a ball placed at ``pos``, as the server just confirmed"""
    balls = [
        {**ball, "pos": list(pos)} if ball["id"] == ball_id else ball
        for ball in state["balls"]
    ]
    return {**state, "balls": balls}


def check_shot(
    header: dict[str, Any],
    frame: bytes,
    state: dict[str, Any],
    previous: dict[str, Any],
) -> dict[str, Any]:
    """Everything a shot and the state after it must agree on; returns the result"""
    index = previous["shot_number"]
    assert header["index"] == index
    assert header["binary_follows"] == 1
    assert header["replay"] is False
    assert header["dt"] > 0
    assert header["duration"] >= 0
    times = [event["time"] for event in header["events"]]
    assert times == sorted(times)
    assert all({"time", "type", "agents"} <= event.keys() for event in header["events"])
    assert set(header["cue"]) == {"V0", "phi", "theta", "a", "b", "cue_ball"}
    result = header["result"]
    assert set(result) >= {
        "player",
        "legal",
        "reason",
        "turn_over",
        "game_over",
        "winner",
        "score",
        "potted",
        "next_player",
    }
    names = [player["name"] for player in previous["players"]]
    assert result["player"] == names[previous["active_player"]]
    if result["legal"]:
        assert result["reason"] == ""
    assert set(result["score"]) == set(names)

    trajectory = decode_shot(frame)
    assert list(trajectory.balls) == [ball["id"] for ball in previous["balls"]]
    for ball_id, track in trajectory.balls.items():
        assert track.samples.shape[1] == 8
        if ball_id in result["potted"]:
            assert track.flags & BallFlag.POCKETED

    assert state["shot_number"] == index + 1
    assert state["scores"] == result["score"]
    assert state["game_over"] is result["game_over"]
    assert state["winner"] == result["winner"]
    if not result["game_over"]:
        assert state["active_player"] == result["next_player"]
        switched = state["active_player"] != previous["active_player"]
        assert switched is (result["turn_over"] and len(names) > 1)
    return result


def first_contact(header: dict[str, Any], cue: str) -> str | None:
    for event in header["events"]:
        ids = [agent["id"] for agent in event["agents"]]
        if event["type"] == "ball_ball" and cue in ids:
            return next(i for i in ids if i != cue)
    return None


# ---------------------------------------------------------------- welcome


def test_welcome_offers_every_game_type_and_table(background: BackgroundServer):
    with connected(background.url) as first:
        welcome = first.hello()
        state = first.new_game("SNOOKER")
    assert welcome["game_types"] == list(GAME_TYPES)
    assert set(welcome["tables"]) == {
        "SEVEN_FOOT_SHOWOOD",
        "SNOOKER_GENERIC",
        "BILLIARD_WIP",
        "SUMTOTHREE_WIP",
    }
    # No game yet: the contract's current-table fields are null ...
    assert welcome["table"] is None
    assert welcome["ball_set"] is None
    assert welcome["ball_radius"] is None
    # ... but every table's geometry and every game type's defaults are there.
    geometries = welcome["table_geometries"]
    assert set(geometries) == set(welcome["tables"])
    assert geometries["SNOOKER_GENERIC"]["table_type"] == "SNOOKER"
    assert geometries["BILLIARD_WIP"]["pockets"] == []
    assert len(geometries["SEVEN_FOOT_SHOWOOD"]["pockets"]) == 6
    defaults = welcome["game_defaults"]
    assert set(defaults) == set(GAME_TYPES)
    assert defaults["NINEBALL"] == {
        "table_name": "SEVEN_FOOT_SHOWOOD",
        "ball_set": "pooltool_pocket",
        "ball_radius": pytest.approx(0.028575),
    }
    assert defaults["THREECUSHION"]["ball_set"] == "billiard"
    assert defaults["SUMTOTHREE"]["ball_set"] is None

    # A client that connects to the running game is told its table.
    with connected(background.url) as second:
        welcome = second.hello()
    assert welcome["table"] == state["table"]
    assert welcome["ball_set"] == "generic_snooker"
    assert welcome["ball_radius"] == pytest.approx(state["ball_radius"])


# ------------------------------------------------------------- the games


def test_eight_ball(client: Client, background: BackgroundServer):
    players = [{"name": "Ann"}, {"name": "Bob"}]
    state = client.new_game("EIGHTBALL", enforce_rules=True, players=players)
    table = state["table"]
    w, l = table["w"], table["l"]
    R = state["ball_radius"]
    assert state["game_type"] == "EIGHTBALL"
    assert state["table_name"] == "SEVEN_FOOT_SHOWOOD"
    assert state["ball_set"] == "pooltool_pocket"
    assert state["settings"] == {
        "enforce_rules": True,
        "three_dimensional": False,
        "cue_collision": True,
    }
    assert state["players"] == players
    assert (state["active_player"], state["shot_number"], state["inning"]) == (0, 0, 0)
    assert len(state["balls"]) == 16
    assert state["cue_ball"] == "cue"
    assert state["ball_in_hand"] == "BEHIND_LINE"
    assert state["movable"] == ["cue"]
    assert state["cueable"] == ["cue"]
    assert "8" not in state["legal_targets"] and len(state["legal_targets"]) == 14
    assert state["call_shot"] is False

    # Ball in hand behind the head string on the break
    cue_before = balls_of(state)["cue"]["pos"]
    ack = client.request(P.MsgType.PLACE_CUE_BALL, ball=None, pos=[w / 2, 0.5 * l])
    assert ack["type"] == P.MsgType.ACK
    assert ack["ok"] is False and "head string" in ack["reason"]
    assert ack["pos"] == cue_before
    ack = client.request(P.MsgType.PLACE_CUE_BALL, pos=[w / 2, HEAD_STRING * l - 0.05])
    assert ack["ok"] is True and ack["reason"] == ""
    assert ack["pos"] == pytest.approx([w / 2, HEAD_STRING * l - 0.05, R])
    assert client.error(P.MsgType.CALL_SHOT, ball="1", pocket="lt") == "not_allowed"
    state = moved(state, "cue", ack["pos"])

    # A break that touches nothing is a foul: ball in hand for Bob, anywhere
    header, frame, after = miss(client, state, table)
    result = check_shot(header, frame, after, state)
    assert result["player"] == "Ann"
    assert result["legal"] is False
    assert result["reason"] == "4 rails must be contacted, or 1 ball potted"
    assert result["turn_over"] is True and result["next_player"] == 1
    assert header["cue"]["cue_ball"] == "cue" and header["cue"]["V0"] == 0.1
    assert after["ball_in_hand"] == "ANYWHERE"
    assert after["movable"] == ["cue"]
    assert after["inning"] == 1
    assert after["call_shot"] is True
    assert any("Illegal shot" in line for line in after["log"])
    state = after

    # Bob must call the shot first
    assert client.error(P.MsgType.SHOOT, V0=1.0, phi=0.0) == "invalid_field"
    assert (
        client.error(P.MsgType.SHOOT, V0=1.0, phi=0.0, theta=0.0, a=0.0, b=0.0)
        == "not_allowed"
    )
    ack = client.request(P.MsgType.CALL_SHOT, ball="8", pocket="lt")
    assert ack["ok"] is False and "legal target" in ack["reason"]
    assert client.error(P.MsgType.CALL_SHOT, ball="1", pocket="zz") == "not_found"
    assert client.error(P.MsgType.CALL_SHOT, ball="99", pocket="lt") == "not_found"
    ack = client.request(P.MsgType.CALL_SHOT, ball="1", pocket="rt")
    assert ack == {"type": P.MsgType.ACK, "re": ack["re"], "ok": True, "reason": ""}

    # Ball in hand anywhere, but not on another ball
    ack = client.request(P.MsgType.PLACE_CUE_BALL, pos=list(xy(state, "1")))
    assert ack["ok"] is False and "overlaps" in ack["reason"]
    ack = client.request(P.MsgType.PLACE_CUE_BALL, ball="cue", pos=[w / 2, l / 2])
    assert ack["ok"] is True
    state = moved(state, "cue", ack["pos"])
    ack = client.request(P.MsgType.PLACE_CUE_BALL, ball="5", pos=[w / 4, l / 2])
    assert ack["ok"] is False and "may not be moved" in ack["reason"]

    # A called shot that touches nothing: foul, Ann has ball in hand
    header, frame, after = miss(client, state, table)
    result = check_shot(header, frame, after, state)
    assert (result["player"], result["legal"]) == ("Bob", False)
    assert result["reason"] == "No ball contacted"
    assert after["active_player"] == 0
    assert after["ball_in_hand"] == "ANYWHERE"
    assert any("called the 1" in line for line in after["log"])
    state = after

    # Game over: Ann sinks the 8 out of turn, so Bob wins. The 8 is moved onto the
    # diagonal of a corner pocket by hand (test only), the cue ball placed behind it.
    pocket = min(table["pockets"], key=lambda p: p["center"][0] + p["center"][1])
    px, py = pocket["center"][:2]
    u = math.sqrt(0.5)
    match = background.server.state["game"]
    assert isinstance(match, Match)
    match.system.balls["8"].state.rvw[0] = [px + 0.25 * u, py + 0.25 * u, R]
    cue_spot = [px + 0.55 * u, py + 0.55 * u]
    assert client.request(P.MsgType.PLACE_CUE_BALL, pos=cue_spot)["ok"] is True
    assert client.request(P.MsgType.CALL_SHOT, ball="2", pocket="rt")["ok"] is True
    header, frame, after = client.shoot(V0=2.0, phi=225.0)
    result = check_shot(header, frame, after, state)
    assert "8" in result["potted"]
    assert first_contact(header, "cue") == "8"
    assert result["legal"] is False
    assert result["game_over"] is True and result["winner"] == "Bob"
    assert after["game_over"] is True and after["winner"] == "Bob"
    assert any("Bob wins" in line for line in after["log"])

    # Nothing more to play, but every shot can be replayed
    assert client.error(P.MsgType.SHOOT, V0=1.0, phi=0, theta=0, a=0, b=0) == (
        "not_allowed"
    )
    assert client.error(P.MsgType.PLACE_CUE_BALL, pos=[w / 2, l / 2]) == "not_allowed"
    assert client.error(P.MsgType.CALL_SHOT, ball="1", pocket="lt") == "not_allowed"
    replay = client.request(P.MsgType.REPLAY, shot_index=2)
    assert replay["replay"] is True
    assert {k: v for k, v in replay.items() if k not in ("re", "replay")} == {
        k: v for k, v in header.items() if k not in ("re", "replay")
    }
    assert client.ws.recv(timeout=TIMEOUT) == frame
    # No state follows a replay: the next message answers the next request.
    assert client.error(P.MsgType.REPLAY, shot_index=3) == "not_found"


def test_nine_ball(client: Client):
    state = client.new_game("NINEBALL", enforce_rules=True)
    table = state["table"]
    w, l = table["w"], table["l"]
    assert state["players"] == [{"name": "Player 1"}, {"name": "Player 2"}]
    assert state["legal_targets"] == ["1"]
    assert state["ball_in_hand"] == "BEHIND_LINE"
    assert state["call_shot"] is False
    assert client.error(P.MsgType.CALL_SHOT, ball="1", pocket="lt") == "not_allowed"

    header, frame, after = miss(client, state, table)
    result = check_shot(header, frame, after, state)
    assert result["legal"] is False and result["turn_over"] is True
    assert after["ball_in_hand"] == "ANYWHERE"
    assert after["legal_targets"] == ["1"]
    # The ruleset respots the cue ball after a foul
    assert xy(after, "cue") == pytest.approx((w / 2, l / 4))
    state = after

    spot = (xy(state, "1")[0], l / 2)
    ack = client.request(P.MsgType.PLACE_CUE_BALL, pos=list(spot))
    assert ack["ok"] is True
    state = moved(state, "cue", ack["pos"])
    header, frame, after = client.shoot(V0=2.0, phi=direction(spot, xy(state, "1")))
    result = check_shot(header, frame, after, state)
    assert result["player"] == "Player 2"
    assert first_contact(header, "cue") == "1"
    assert result["reason"] not in ("No ball contacted", "Lowest ball not hit first")
    if result["legal"]:
        assert after["ball_in_hand"] == "NONE"
    else:
        assert after["ball_in_hand"] == "ANYWHERE"


def test_three_cushion(client: Client):
    state = client.new_game("THREECUSHION", enforce_rules=True)
    table = state["table"]
    assert state["table_name"] == "BILLIARD_WIP"
    assert table["pockets"] == []
    assert state["ball_set"] == "billiard"
    assert state["ball_radius"] == pytest.approx(0.03075)
    assert state["ball_in_hand"] == "NONE"
    assert state["cue_ball"] == "white" and state["cueable"] == ["white"]
    assert client.error(P.MsgType.PLACE_CUE_BALL, pos=[0.5, 0.5]) == "not_allowed"
    assert client.error(P.MsgType.CALL_SHOT, ball="red", pocket="lb") == "not_allowed"
    assert (
        client.error(
            P.MsgType.SHOOT, V0=1.0, phi=0, theta=0, a=0, b=0, cue_ball="yellow"
        )
        == "invalid_field"
    )

    # No point: the cue ball passes to the other player, who plays the yellow
    header, frame, after = miss(client, state, table)
    result = check_shot(header, frame, after, state)
    assert result["legal"] is True and result["turn_over"] is True
    assert result["score"] == {"Player 1": 0, "Player 2": 0}
    assert after["cue_ball"] == "yellow" and after["cueable"] == ["yellow"]
    state = after

    phi = direction(xy(state, "yellow"), xy(state, "red"))
    header, frame, after = client.shoot(V0=2.0, phi=phi, b=0.2, cue_ball=None)
    result = check_shot(header, frame, after, state)
    assert header["cue"]["cue_ball"] == "yellow"
    assert first_contact(header, "yellow") == "red"
    assert result["player"] == "Player 2" and result["legal"] is True


def test_three_cushion_points_keep_the_turn_and_end_the_game(
    client: Client, monkeypatch: pytest.MonkeyPatch
):
    """E3.11: what the ruleset awards reaches the result and the state. Making a real
    three-cushion point needs a crafted shot; pooltool's own rule decides that, so here
    every shot counts as a point and ptserver's reporting is what is checked."""
    import pooltool.ruleset.three_cushion as three_cushion

    monkeypatch.setattr(three_cushion, "is_point", lambda shot: True)
    state = client.new_game("THREECUSHION", enforce_rules=True)
    table = state["table"]
    for points in range(1, 11):
        header, frame, after = miss(client, state, table)
        result = check_shot(header, frame, after, state)
        assert result["legal"] is True
        assert result["score"] == {"Player 1": points, "Player 2": 0}
        assert after["scores"] == result["score"]
        if points < 10:
            assert result["turn_over"] is False and result["next_player"] == 0
            assert after["active_player"] == 0 and after["cue_ball"] == "white"
            assert after["game_over"] is False
        state = after
    # The tenth point wins (pooltool's default race to 10).
    assert result["game_over"] is True and result["winner"] == "Player 1"
    assert state["game_over"] is True and state["winner"] == "Player 1"
    assert client.error(P.MsgType.SHOOT, V0=1.0, phi=0, theta=0, a=0, b=0) == (
        "not_allowed"
    )


def _put(background: BackgroundServer, ball_id: str, x: float, y: float) -> None:
    """Move a ball by hand (test only), as test_eight_ball does for the 8"""
    match = background.server.state["game"]
    assert isinstance(match, Match)
    ball = match.system.balls[ball_id]
    ball.state.rvw[0] = [x, y, ball.params.R]
    ball.state.rvw[1] = 0.0
    ball.state.rvw[2] = 0.0


def _corner(table: dict[str, Any]) -> tuple[float, float]:
    pocket = min(table["pockets"], key=lambda p: p["center"][0] + p["center"][1])
    return pocket["center"][0], pocket["center"][1]


def test_nine_ball_game_over_on_the_nine(client: Client, background: BackgroundServer):
    """E3.11: the 9 potted legally (off the 1) ends the game; nothing more to play"""
    state = client.new_game("NINEBALL", enforce_rules=True)
    table = state["table"]
    header, frame, after = miss(client, state, table)  # a foul: Player 2, ball in hand
    check_shot(header, frame, after, state)
    state = after
    # A straight combination along the near corner's diagonal: cue, 1, 9, pocket.
    px, py = _corner(table)
    R = state["ball_radius"]
    u = math.sqrt(0.5)
    _put(background, "9", px + 0.20 * u, py + 0.20 * u)
    _put(
        background, "1", px + (0.20 + 2 * R + 0.01) * u, py + (0.20 + 2 * R + 0.01) * u
    )
    cue_spot = [px + 0.70 * u, py + 0.70 * u]
    assert client.request(P.MsgType.PLACE_CUE_BALL, pos=cue_spot)["ok"] is True
    header, frame, after = client.shoot(V0=2.0, phi=225.0, b=-0.4)
    result = check_shot(header, frame, after, state)
    assert first_contact(header, "cue") == "1"
    assert "9" in result["potted"] and "cue" not in result["potted"]
    assert result["legal"] is True, result["reason"]
    assert result["game_over"] is True and result["winner"] == "Player 2"
    assert after["game_over"] is True and after["winner"] == "Player 2"
    assert client.error(P.MsgType.SHOOT, V0=1.0, phi=0, theta=0, a=0, b=0) == (
        "not_allowed"
    )


def test_snooker_a_red_potted_scores_and_the_colours_are_on(
    client: Client, background: BackgroundServer
):
    """E3.11: a legal red: one point, the same player, the colours next"""
    state = client.new_game("SNOOKER", enforce_rules=True)
    table = state["table"]
    w = table["w"]
    brown = xy(state, "brown")
    spot = (0.42 * w, brown[1] - 0.1)
    ack = client.request(P.MsgType.PLACE_CUE_BALL, ball="white", pos=list(spot))
    assert ack["ok"] is True
    state = moved(state, "white", ack["pos"])
    # red_01 on the line from the white to the near corner pocket, 0.2 m from the white.
    px, py = _corner(table)
    length = math.hypot(px - spot[0], py - spot[1])
    ux, uy = (px - spot[0]) / length, (py - spot[1]) / length
    red = (spot[0] + 0.2 * ux, spot[1] + 0.2 * uy)
    _put(background, "red_01", *red)
    state = moved(state, "red_01", [*red, state["ball_radius"]])
    header, frame, after = client.shoot(
        V0=2.0, phi=direction(spot, (px, py)), b=-0.4, cue_ball="white"
    )
    result = check_shot(header, frame, after, state)
    assert first_contact(header, "white") == "red_01"
    assert result["potted"] == ["red_01"]
    assert result["legal"] is True, result["reason"]
    assert result["score"] == {"Player 1": 1, "Player 2": 0}
    assert result["turn_over"] is False and after["active_player"] == 0
    colours = {"yellow", "green", "brown", "blue", "pink", "black"}
    assert set(after["legal_targets"]) == colours


def test_snooker(client: Client):
    state = client.new_game("SNOOKER", enforce_rules=True)
    table = state["table"]
    w, l = table["w"], table["l"]
    assert state["ball_set"] == "generic_snooker"
    assert len(state["balls"]) == 22
    assert state["ball_in_hand"] == "SEMICIRCLE"
    assert state["movable"] == ["white"] and state["cue_ball"] == "white"
    assert len(state["legal_targets"]) == 15
    assert (
        client.error(P.MsgType.CALL_SHOT, ball="red_01", pocket="lb") == "not_allowed"
    )

    # The D: behind the baulk line and within its radius of the brown spot
    brown = xy(state, "brown")
    for outside in ([w / 2, 0.3 * l], [0.05 * w, brown[1] - 0.01]):
        ack = client.request(P.MsgType.PLACE_CUE_BALL, ball="white", pos=outside)
        assert ack["ok"] is False and ack["reason"] == "inside the D only"
    spot = (0.42 * w, brown[1] - 0.1)
    ack = client.request(P.MsgType.PLACE_CUE_BALL, ball="white", pos=list(spot))
    assert ack["ok"] is True
    state = moved(state, "white", ack["pos"])

    # In-off straight into the near corner pocket: foul, 4 points to Player 2,
    # ball in hand in the D
    pocket = min(table["pockets"], key=lambda p: p["center"][0] + p["center"][1])
    header, frame, after = client.shoot(
        V0=2.0, phi=direction(spot, tuple(pocket["center"][:2]))
    )
    result = check_shot(header, frame, after, state)
    assert result["potted"] == ["white"]
    assert result["legal"] is False and result["reason"] == "Cue ball in pocket!"
    assert result["score"] == {"Player 1": 0, "Player 2": 4}
    assert decode_shot(frame).balls["white"].flags & BallFlag.POCKETED
    assert after["ball_in_hand"] == "SEMICIRCLE"
    assert balls_of(after)["white"]["on_table"] is True  # respotted
    state = after

    ack = client.request(P.MsgType.PLACE_CUE_BALL, pos=list(spot))
    assert ack["ok"] is True
    state = moved(state, "white", ack["pos"])
    header, frame, after = miss(client, state, table)
    result = check_shot(header, frame, after, state)
    assert result["reason"] == "No ball contacted!"
    assert result["score"] == {"Player 1": 4, "Player 2": 4}
    assert after["ball_in_hand"] == "NONE"
    assert client.error(P.MsgType.PLACE_CUE_BALL, pos=list(spot)) == "not_allowed"


def test_sum_to_three_in_3d(client: Client):
    state = client.new_game("SUMTOTHREE", enforce_rules=True, three_dimensional=True)
    assert state["settings"]["three_dimensional"] is True
    assert state["ball_set"] is None
    assert state["ball_in_hand"] == "NONE"
    assert state["cueable"] == ["cue"] and state["legal_targets"] == ["object"]
    for _ in range(2):
        phi = direction(xy(state, "cue"), xy(state, "object"))
        header, frame, after = client.shoot(V0=2.0, phi=phi, theta=5.0)
        result = check_shot(header, frame, after, state)
        assert first_contact(header, "cue") == "object"
        assert result["legal"] is True
        state = after
    assert state["shot_number"] == 2


def test_free_play_moves_and_strikes_any_ball(client: Client):
    state = client.new_game("EIGHTBALL", cue_collision=False)
    assert state["settings"] == {
        "enforce_rules": False,
        "three_dimensional": False,
        "cue_collision": False,
    }
    assert state["ball_in_hand"] == "ANYWHERE"
    assert state["movable"] is None and state["cueable"] is None
    table = state["table"]
    ack = client.request(
        P.MsgType.PLACE_CUE_BALL, ball="5", pos=[table["w"] / 2, table["l"] / 2]
    )
    assert ack["ok"] is True
    state = {**moved(state, "5", ack["pos"]), "cue_ball": "5"}
    header, frame, after = miss(client, state, table)
    result = check_shot(header, frame, after, state)
    assert header["cue"]["cue_ball"] == "5"
    assert result["legal"] is True and result["turn_over"] is False


# ------------------------------------------------------- invalid messages


def test_invalid_messages_are_answered_and_the_connection_survives(client: Client):
    stroke = {"V0": 1.0, "phi": 0.0, "theta": 0.0, "a": 0.0, "b": 0.0}
    # Nothing but new_game before a game exists
    assert client.error(P.MsgType.SHOOT, **stroke) == "not_allowed"
    assert client.error(P.MsgType.PLACE_CUE_BALL, pos=[0.5, 0.5]) == "not_allowed"
    assert client.error(P.MsgType.CALL_SHOT, ball="1", pocket="lb") == "not_allowed"
    assert client.error(P.MsgType.REPLAY, shot_index=0) == "not_allowed"

    for fields in (
        {},
        {"game_type": "POOL"},
        {"game_type": "Nine Ball"},
        {"game_type": 9},
        {"game_type": "NINEBALL", "table": "BIG"},
        {"game_type": "NINEBALL", "players": "Ann"},
        {"game_type": "NINEBALL", "players": []},
        {"game_type": "NINEBALL", "players": ["Ann"]},
        {"game_type": "NINEBALL", "players": [{"name": ""}]},
        {"game_type": "NINEBALL", "players": [{"name": "A"}, {"name": "A"}]},
        {"game_type": "THREECUSHION", "players": [{"name": "Solo"}]},
        {"game_type": "NINEBALL", "enforce_rules": "yes"},
    ):
        assert client.error(P.MsgType.NEW_GAME, **fields) == "invalid_field", fields

    client.new_game("NINEBALL", enforce_rules=True)
    for bad in (
        {"phi": None},
        {"V0": 0.0},
        {"V0": -1.0},
        {"V0": MAX_V0 + 1},
        {"V0": "fast"},
        {"V0": True},
        {"theta": 91.0},
        {"theta": -1.0},
        {"a": 1.5},
        {"a": 0.8, "b": 0.8},
    ):
        fields = {k: v for k, v in {**stroke, **bad}.items() if v is not None}
        assert client.error(P.MsgType.SHOOT, **fields) == "invalid_field", bad
    assert client.error(P.MsgType.SHOOT, **stroke, cue_ball="ghost") == "not_found"
    assert client.error(P.MsgType.PLACE_CUE_BALL, pos=[0.5]) == "invalid_field"
    assert client.error(P.MsgType.PLACE_CUE_BALL, pos="here") == "invalid_field"
    assert client.error(P.MsgType.PLACE_CUE_BALL, pos=[0.5, True]) == "invalid_field"
    assert client.error(P.MsgType.PLACE_CUE_BALL, ball="9x", pos=[0.4, 0.4]) == (
        "not_found"
    )
    ack = client.request(P.MsgType.PLACE_CUE_BALL, pos=[-1.0, 0.3])
    assert ack["ok"] is False and ack["reason"] == "outside the playing surface"
    assert client.error(P.MsgType.CALL_SHOT, ball="1", pocket="lb") == "not_allowed"
    assert client.error(P.MsgType.REPLAY, shot_index=0) == "not_found"
    assert client.error(P.MsgType.REPLAY, shot_index="0") == "invalid_field"

    # Broken framing
    client.ws.send(b"\x00\x01")
    assert client.receive()["code"] == "bad_message"
    client.ws.send(P.encode({"type": P.MsgType.SHOOT, "id": 99, "binary_follows": 1}))
    client.ws.send("not binary")
    error = client.receive()
    assert (error["code"], error["re"]) == ("bad_message", 99)
    client.ws.send(P.encode({"type": P.MsgType.SHOOT, "id": -1}))
    assert client.receive()["code"] == "bad_message"
    client.ws.send("[1, 2]")
    assert client.receive()["code"] == "bad_message"
    assert client.error("no_such_type") == "unknown_type"

    # Still connected and the game untouched
    ack = client.request(P.MsgType.PLACE_CUE_BALL, pos=[0.4, 0.3])
    assert ack["ok"] is True
    assert client.error(P.MsgType.HELLO, protocol=1, mode="game") == "not_allowed"


# --------------------------------------------------------- the link itself


def test_bound_to_loopback_only(background: BackgroundServer):
    port = background.port
    assert background.server.addresses == [("127.0.0.1", port)]
    # Every other IPv4 address of this machine (the network side) is closed.
    others = {
        str(info[4][0])
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET)
    } - {"127.0.0.1"}
    for address in others:
        with pytest.raises(OSError):
            socket.create_connection((address, port), timeout=2).close()


def test_entry_point_imports_no_numpy_before_limiting_threads(monkeypatch):
    code = (
        "import sys; import ptserver.__main__; "
        "print('numpy' in sys.modules, 'numba' in sys.modules)"
    )
    out = subprocess.run(
        [sys.executable, "-c", code],
        cwd=REPO,
        capture_output=True,
        text=True,
        timeout=60,
        check=True,
    )
    assert out.stdout.split() == ["False", "False"]

    for name in ("OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "OMP_NUM_THREADS"):
        monkeypatch.delenv(name, raising=False)
    monkeypatch.setenv("NUMEXPR_NUM_THREADS", "4")
    limit_blas_threads()
    assert os.environ["OPENBLAS_NUM_THREADS"] == "1"
    assert os.environ["MKL_NUM_THREADS"] == "1"
    assert os.environ["OMP_NUM_THREADS"] == "1"
    assert os.environ["NUMEXPR_NUM_THREADS"] == "4"  # the caller's choice stands


def test_log_file_keeps_stderr_empty(tmp_path: Path):
    """With --log-file, nothing depends on the parent reading stderr (a full pipe
    would stop the server)"""
    log_file = tmp_path / "ptserver.log"
    proc = subprocess.Popen(
        [sys.executable, "-m", "ptserver", "--once", "--no-warmup"]
        + ["--log-file", str(log_file)],
        cwd=REPO,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    try:
        assert proc.stdout is not None
        line = proc.stdout.readline().strip()
        assert line.startswith(P.PORT_LINE_PREFIX), line
        with connected(f"ws://127.0.0.1:{line.removeprefix(P.PORT_LINE_PREFIX)}") as c:
            c.hello()
        assert proc.wait(timeout=30) == 0
        out, err = proc.communicate()
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.communicate()
    assert (out, err) == ("", "")
    text = log_file.read_text(encoding="utf-8")
    assert "listening on ws://127.0.0.1:" in text
    assert "port line sent" in text


def test_numba_cache_dir_too_deep_for_windows(monkeypatch):
    monkeypatch.setenv("NUMBA_CACHE_DIR", "C:\\" + "deep\\" * 40)
    warning = check_numba_cache_dir()
    if sys.platform == "win32" and not _long_paths_enabled():
        assert warning is not None and "NUMBA_CACHE_DIR" in warning
    else:
        assert warning is None
    monkeypatch.setenv("NUMBA_CACHE_DIR", "C:\\nc")
    assert check_numba_cache_dir() is None


# ------------------------------------------------------------- measurements


def _start_to_ready(env: dict[str, str]) -> tuple[float, float]:
    """Run ``python -m ptserver --once`` and return the seconds from starting the
    process to the port line and to ``ready``"""
    started = time.perf_counter()
    proc = subprocess.Popen(
        [sys.executable, "-m", "ptserver", "--once"],
        cwd=REPO,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        text=True,
    )
    try:
        assert proc.stdout is not None
        line = proc.stdout.readline().strip()
        port_line = time.perf_counter() - started
        assert line.startswith(P.PORT_LINE_PREFIX), line
        url = f"ws://127.0.0.1:{line.removeprefix(P.PORT_LINE_PREFIX)}"
        with connected(url) as client:
            if not client.hello()["ready"]:
                frame = client.ws.recv(timeout=600)
                assert isinstance(frame, str) and P.decode(frame) == {"type": "ready"}
            ready = time.perf_counter() - started
        assert proc.wait(timeout=30) == 0  # --once: the server stops with the client
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.communicate()
    return port_line, ready


def test_start_to_ready_with_the_numba_cache():
    """A bound, not just a measurement (E3.15): the second start finds the cache the first
    one filled. CONTRACT 2 measured 2.4 to 5.8 s to ready; the bounds leave room for a busy
    machine but fail when the cache is not used (about 30 s or more)."""
    _start_to_ready(dict(os.environ))  # fills the cache if this machine's is cold
    port_line, ready = _start_to_ready(dict(os.environ))
    print(f"\nstart to port line {port_line:.2f} s, to ready {ready:.2f} s (cache)")
    assert port_line < 5.0
    assert ready - port_line < 15.0


@pytest.mark.skipif(
    not os.environ.get("PTSERVER_MEASURE_COLD"),
    reason="measurement: compiles all of pooltool (about 30 s); set "
    "PTSERVER_MEASURE_COLD=1 to run",
)
def test_start_to_ready_cold(tmp_path: Path):
    cache = tmp_path / "nc"
    env = {**os.environ, "NUMBA_CACHE_DIR": str(cache)}
    cold = _start_to_ready(env)
    warm = _start_to_ready(env)
    print(
        f"\ncold: port line {cold[0]:.2f} s, ready {cold[1]:.2f} s; "
        f"same cache again: port line {warm[0]:.2f} s, ready {warm[1]:.2f} s"
    )
    assert warm[1] < cold[1]


def test_shoot_to_shot_latency_per_game_type():
    """One shot per game type after the warm-up, like the first shot of a game"""
    lines = []
    with (
        serve_in_background(P.Mode.GAME, warmup=warm_up) as bg,
        connected(bg.url) as client,
    ):
        if not client.hello()["ready"]:
            assert client.receive() == {"type": "ready"}
        for game_type in GAME_TYPES:
            state = client.new_game(game_type, enforce_rules=True)
            cue = state["cue_ball"]
            # The first legal target; three-cushion has none, so the next ball
            targets = state["legal_targets"] or [
                ball_id for ball_id in balls_of(state) if ball_id != cue
            ]
            phi = direction(xy(state, cue), xy(state, targets[0]))
            header, frame, _ = client.shoot(V0=3.0, phi=phi)
            match = bg.server.state["game"]
            assert isinstance(match, Match)
            sent = match.timings[-1]["sent"]
            lines.append(
                f"{game_type:13s} round trip {1000 * client.round_trips[-1]:7.1f} ms,"
                f" shoot to sent {1000 * sent:7.1f} ms (simulate "
                f"{1000 * match.timings[-1]['simulate']:6.1f} ms), "
                f"{len(header['events'])} events, {len(frame)} bytes"
            )
            assert client.round_trips[-1] < 10.0
    print("\n" + "\n".join(lines))


def test_replayed_frame_is_identical_after_respotting():
    """The ruleset respots balls in the shot it referees; the history keeps the shot
    as simulated, so a replay encodes the same frame"""
    match = Match(GameType.NINEBALL, enforce_rules=True)
    stroke = match.check_stroke(
        {"V0": 0.1, "phi": 270.0, "theta": 0.0, "a": 0.0, "b": 0.0}
    )
    played = match.play(stroke)
    assert played.header["result"]["legal"] is False  # a break that touches nothing
    # The cue ball was respotted for the next shot ...
    np.testing.assert_allclose(
        match.system.balls["cue"].state.rvw[0][:2],
        [match.system.table.w / 2, match.system.table.l / 4],
    )
    # ... but the shot in the history still ends where it stopped.
    header, shot = match.replay(0)
    assert header == {**played.header, "replay": True}
    assert encode_shot(shot, played.header["dt"]) == played.frame
    assert not np.allclose(
        shot.balls["cue"].state.rvw[0], match.system.balls["cue"].state.rvw[0]
    )
