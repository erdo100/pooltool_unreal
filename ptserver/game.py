"""Game logic behind ``new_game``, ``place_cue_ball``, ``call_shot``, ``shoot`` and
``replay``, for all five game types.

Owner: package A2. The rules are pooltool's own rulesets (:mod:`pooltool.ruleset`),
reused unchanged; this module only drives them the way pooltool's Panda3D game does
(``pooltool.ani.animate.Game`` and the modes under ``pooltool.ani.modes``): build the
rack, take a stroke, simulate, let the ruleset process and advance, start the next
shot from the end of the last one.

:class:`Match` holds one game and knows nothing about the network, so it can be used
and tested without a server; the ``_handle_*`` coroutines put it on the wire. The
running match is ``server.state["game"]`` and its played shots (``System`` objects as
simulated, before the ruleset respots any ball) are ``server.state["shots"]``.

pooltool is imported at the top on purpose: :func:`ptserver.server.install_handlers`
imports this module before the server listens, so pooltool is fully imported on one
thread before the warm-up thread and the handlers use it. (Importing it from two
threads at once fails on pooltool's circular imports.)
"""

from __future__ import annotations

import asyncio
import contextlib
import functools
import logging
import math
import os
import time
from collections.abc import Coroutine, Mapping, Sequence
from dataclasses import dataclass, field
from typing import Any, Final, TypeVar

import numpy as np

import pooltool.constants as const
from pooltool.ai.aim import at_ball
from pooltool.evolution.engine import SimulationEngine
from pooltool.evolution.event_based.simulate import simulate
from pooltool.game.datatypes import GameType
from pooltool.layouts import get_rack, snooker_color_locs
from pooltool.objects.ball.datatypes import Ball
from pooltool.objects.cue.datatypes import Cue
from pooltool.objects.table.collection import (
    TableName,
    _default_game_type_map,  # pyright: ignore[reportPrivateUsage]
    prebuilt_specs,
)
from pooltool.objects.table.datatypes import Table
from pooltool.physics.resolve import Resolver
from pooltool.ruleset import BallInHandOptions, Player, Ruleset, get_ruleset
from pooltool.ruleset.utils import get_pocketed_ball_ids_during_shot
from pooltool.system.datatypes import System
from ptserver import protocol as P
from ptserver.geometry import table_geometry
from ptserver.server import Connection, Message, Server
from ptserver.trajectory import DEFAULT_DT, encode_shot, shot_header

log = logging.getLogger("ptserver.game")

T = TypeVar("T")

AFTER_LOST_SHOT: Final = "after_lost_shot"
"""``server.state`` key of an ``async`` callable run under the game lock after a
``shoot`` whose connection closed during its simulation has finished it (sessions save
the game there)."""

DT: Final = DEFAULT_DT
"""Sample spacing of the trajectory frames this server sends, in seconds."""

DEFAULT_PLAYERS: Final = ("Player 1", "Player 2")
"""pooltool's own default players (``pooltool.ani.animate.Game``)."""

MAX_PLAYERS: Final = 8
"""More would make the HUD unreadable; pooltool's rulesets take any number."""

MAX_V0: Final = 15.0
"""Largest cue speed accepted, m/s. pooltool's GUI stops at 7 m/s
(``ani.constants.max_stroke_speed``); 15 m/s is beyond any human break and keeps a bad
input from running one simulation for long."""

HEAD_STRING: Final = 0.25
"""The head string as a fraction of the table length. pooltool's racks put the foot
spot at 3/4 of the length and the cue ball behind 1/4 (``pooltool.layouts``), which is
where ``BallInHandOptions.BEHIND_LINE`` places the ball."""

_EPS: Final = 1e-9

_GAME_TYPES: Final = {game_type.name: game_type for game_type in GameType}
_TABLES: Final = {table.name: table for table in TableName}


@dataclass(frozen=True)
class Stroke:
    """A checked ``shoot`` request"""

    V0: float
    phi: float
    theta: float
    a: float
    b: float
    cue_ball: str

    def as_json(self) -> dict[str, Any]:
        return {
            "V0": self.V0,
            "phi": self.phi,
            "theta": self.theta,
            "a": self.a,
            "b": self.b,
            "cue_ball": self.cue_ball,
        }


@dataclass
class PlayedShot:
    """A simulated and refereed shot, ready to send"""

    index: int
    header: dict[str, Any]
    """The ``shot`` message's fields, without the envelope."""
    frame: bytes
    """The binary trajectory frame."""
    timing: dict[str, float] = field(default_factory=dict)
    """Seconds spent in ``simulate``, ``encode`` and ``rules``; the handler adds
    ``sent`` (from receiving ``shoot`` until the frame is sent)."""


class Match:
    """One game, from ``new_game`` to game over

    The rules are ``pooltool.ruleset``'s, unchanged. This class holds the current
    position (an unsimulated :class:`pooltool.System`), the ruleset with its shot
    constraints, scores and log, and every shot played.

    Args:
        game_type: The game.
        table_name: The table; ``None`` is the game type's default table.
        players: Player names, in playing order.
        enforce_rules: pooltool's gameplay setting: ``False`` plays without rules
            (pooltool's ruleless mode, every ball can be moved and struck).
        three_dimensional: Simulate in 3D (pooltool's ``three_dimensional``).
        cue_collision: Stored and echoed; Unreal's cue enforces it.

    Raises:
        ptserver.protocol.ProtocolError: ``invalid_field`` for players the ruleset
            cannot take.
    """

    def __init__(
        self,
        game_type: GameType,
        table_name: TableName | None = None,
        players: Sequence[str] = DEFAULT_PLAYERS,
        *,
        enforce_rules: bool = False,
        three_dimensional: bool = False,
        cue_collision: bool = True,
    ) -> None:
        _check_players(game_type, players)
        self.game_type = game_type
        self.table_name = (
            _default_game_type_map[game_type] if table_name is None else table_name
        )
        self.settings = {
            "enforce_rules": enforce_rules,
            "three_dimensional": three_dimensional,
            "cue_collision": cue_collision,
        }
        ruleset_class = get_ruleset(game_type, enforce_rules=enforce_rules)
        self.ruleset: Ruleset = ruleset_class(
            players=[Player(name) for name in players]
        )

        # As pooltool's Game._create_system does it
        table = Table.from_table_specs(prebuilt_specs(self.table_name))
        balls = get_rack(
            game_type=game_type,
            table=table,
            ball_params=None,
            ballset=None,
            spacing_factor=1e-3,
        )
        cue = Cue.from_game_type(game_type)
        cue.cue_ball_id = self.ruleset.shot_constraints.cueball(balls)
        self.system = System(table=table, balls=balls, cue=cue)
        """The current position: where the balls are before the next shot."""

        self.engine = SimulationEngine(
            is_3d=three_dimensional, resolver=Resolver.default(is_3d=three_dimensional)
        )
        self.table_json = table_geometry(table)
        first = next(iter(balls.values()))
        self.ball_set: str | None = (
            first.ballset.name if first.ballset is not None else None
        )
        self.ball_radius = float(first.params.R)
        self.shots: list[System] = []
        """Every shot played, as simulated (before the ruleset respots balls)."""
        self.headers: list[dict[str, Any]] = []
        """The ``shot`` fields sent for each shot, for ``replay``."""
        self.timings: list[dict[str, float]] = []
        """:attr:`PlayedShot.timing` of each shot."""
        self.game_over = False
        self.winner: str | None = None
        self._log_sent = 0

    # ---------------------------------------------------------------- state

    @property
    def players(self) -> list[Player]:
        return self.ruleset.players

    def scores(self) -> dict[str, float]:
        score = self.ruleset.score
        return {player.name: score.get(player.name, 0) for player in self.players}

    def state(self, *, with_table: bool = False) -> dict[str, Any]:
        """The ``state`` message's fields: the position for the next shot

        Each call hands out the ruleset's log messages added since the previous call.
        """
        constraints = self.ruleset.shot_constraints
        fields: dict[str, Any] = {
            "game_type": self.game_type.name,
            "table_name": self.table_name.name,
        }
        if with_table:
            fields["table"] = self.table_json
        fields.update(
            ball_set=self.ball_set,
            ball_radius=self.ball_radius,
            settings=dict(self.settings),
            players=[{"name": player.name} for player in self.players],
            active_player=self.ruleset.active_idx,
            scores=self.scores(),
            shot_number=len(self.shots),
            inning=self.ruleset.turn_number,
            balls=[_ball_json(ball) for ball in self.system.balls.values()],
            cue_ball=self.system.cue.cue_ball_id,
            ball_in_hand=constraints.ball_in_hand.name,
            movable=_optional_list(constraints.movable),
            cueable=_optional_list(constraints.cueable),
            legal_targets=list(constraints.hittable),
            call_shot=constraints.call_shot,
            ball_call=constraints.ball_call,
            pocket_call=constraints.pocket_call,
            game_over=self.game_over,
            winner=self.winner,
            log=self._new_log_messages(),
        )
        return fields

    def _new_log_messages(self) -> list[str]:
        msgs = self.ruleset.log.msgs
        new = [str(msg["msg"]) for msg in msgs[self._log_sent :] if not msg["quiet"]]
        self._log_sent = len(msgs)
        return new

    # ----------------------------------------------------------- ball in hand

    def place_cue_ball(
        self, ball_id: str | None, x: float, y: float
    ) -> tuple[bool, str, list[float]]:
        """Place a ball by hand, if the ruleset's ball-in-hand allows it there

        Returns ``(ok, reason, pos)``; when not ``ok`` nothing changed and ``pos`` is
        where the ball still is.

        Raises:
            ptserver.protocol.ProtocolError: ``not_allowed`` without ball in hand or
                after the game; ``not_found`` for an unknown ball.
        """
        self._check_playing()
        constraints = self.ruleset.shot_constraints
        option = constraints.ball_in_hand
        if option is BallInHandOptions.NONE:
            raise P.ProtocolError(
                P.ErrorCode.NOT_ALLOWED, "the player has no ball in hand"
            )
        ball_id = self.system.cue.cue_ball_id if ball_id is None else ball_id
        ball = self._ball(ball_id)
        pos = _vec(ball.state.rvw[0])
        movable = constraints.movable
        if movable is not None and ball_id not in movable:
            return False, f"the '{ball_id}' ball may not be moved", pos
        if ball.state.s in const.out_of_play:
            return False, f"the '{ball_id}' ball is not on the table", pos

        table = self.system.table
        R = float(ball.params.R)
        if not (R <= x <= table.w - R and R <= y <= table.l - R):
            return False, "outside the playing surface", pos
        if option is BallInHandOptions.BEHIND_LINE:
            line = HEAD_STRING * table.l
            if y > line + _EPS:
                return False, f"behind the head string only (y <= {line:.4f} m)", pos
        elif option is BallInHandOptions.SEMICIRCLE:
            cx, cy, radius = _semicircle(table)
            if y > cy + _EPS or math.hypot(x - cx, y - cy) > radius + _EPS:
                return False, "inside the D only", pos

        new = np.array([x, y, R], dtype=np.float64)
        for other in self.system.balls.values():
            if other is ball or other.state.s in const.out_of_play:
                continue
            # pooltool's own placement test (ani/modes/ball_in_hand.py): touching
            # counts as overlapping.
            gap = float(np.linalg.norm(other.state.rvw[0] - new))
            if gap <= R + float(other.params.R):
                return False, f"overlaps the '{other.id}' ball", pos

        ball.state.rvw[0] = new
        ball.state.rvw[1] = 0.0
        ball.state.rvw[2] = 0.0
        ball.state.s = const.stationary
        return True, "", _vec(new)

    # --------------------------------------------------------------- calling

    def call_shot(self, ball_id: str, pocket_id: str) -> tuple[bool, str]:
        """Call a ball and a pocket, as pooltool's call-shot mode does

        Raises:
            ptserver.protocol.ProtocolError: ``not_allowed`` when this shot needs no
                call or the game is over; ``not_found`` for an unknown ball or pocket.
        """
        self._check_playing()
        constraints = self.ruleset.shot_constraints
        if not constraints.call_shot:
            raise P.ProtocolError(P.ErrorCode.NOT_ALLOWED, "this shot needs no call")
        ball = self._ball(ball_id)
        if pocket_id not in self.system.table.pockets:
            raise P.ProtocolError(
                P.ErrorCode.NOT_FOUND, f"the table has no pocket '{pocket_id}'"
            )
        if ball_id not in constraints.hittable:
            return False, f"the '{ball_id}' ball is not a legal target"
        if ball.state.s in const.out_of_play:
            return False, f"the '{ball_id}' ball is not on the table"
        constraints.ball_call = ball_id
        constraints.pocket_call = pocket_id
        player = self.ruleset.active_player.name
        self.ruleset.log.add_msg(
            f"{player} called the {ball_id} in the '{pocket_id}' pocket",
            sentiment="neutral",
        )
        return True, ""

    # -------------------------------------------------------------- shooting

    def check_stroke(self, msg: Mapping[str, Any]) -> Stroke:
        """Check a ``shoot`` request against the protocol and the shot constraints

        The fields are checked first, so a malformed request is ``invalid_field``
        whatever the state of the game.

        Raises:
            ptserver.protocol.ProtocolError: ``invalid_field``, ``not_found`` or
                ``not_allowed``.
        """
        V0 = P.require(msg, "V0", float)
        phi = P.require(msg, "phi", float)
        theta = P.require(msg, "theta", float)
        a = P.require(msg, "a", float)
        b = P.require(msg, "b", float)
        cue_ball = P.optional(msg, "cue_ball", str, self.system.cue.cue_ball_id)
        if not 0.0 < V0 <= MAX_V0:
            raise _invalid(f"V0 must be in (0, {MAX_V0}] m/s, got {V0}")
        if not 0.0 <= theta <= 90.0:
            raise _invalid(f"theta must be in [0, 90] degrees, got {theta}")
        if not (-1.0 <= a <= 1.0 and -1.0 <= b <= 1.0):
            raise _invalid(f"a and b must be in [-1, 1], got a={a}, b={b}")
        if a * a + b * b > 1.0:
            raise _invalid(
                f"the contact point must be on the ball (a^2 + b^2 <= 1), "
                f"got a={a}, b={b}"
            )
        self._check_playing()
        constraints = self.ruleset.shot_constraints
        if not constraints.can_shoot():
            raise P.ProtocolError(
                P.ErrorCode.NOT_ALLOWED, "this shot must be called first (call_shot)"
            )
        ball = self._ball(cue_ball)
        cueable = constraints.cueable
        if cueable is not None and cue_ball not in cueable:
            raise _invalid(f"the '{cue_ball}' ball may not be struck now")
        if ball.state.s in const.out_of_play:
            raise _invalid(f"the '{cue_ball}' ball is not on the table")
        return Stroke(V0=V0, phi=phi % 360.0, theta=theta, a=a, b=b, cue_ball=cue_ball)

    def play(self, stroke: Stroke) -> PlayedShot:
        """Simulate the stroke, encode it, referee it, and move to the next position

        Heavy (``simulate``); the handler runs it in a worker thread. If simulating
        or encoding raises, the position, the ruleset and the history are unchanged.
        (If pooltool's ruleset itself raises, its own state may be half updated.)
        """
        t0 = time.perf_counter()
        shot = self.system.copy()
        shot.strike(
            V0=stroke.V0,
            phi=stroke.phi,
            theta=stroke.theta,
            a=stroke.a,
            b=stroke.b,
            cue_ball_id=stroke.cue_ball,
        )
        simulate(shot, engine=self.engine, inplace=True)
        t1 = time.perf_counter()
        frame = encode_shot(shot, DT)
        t2 = time.perf_counter()

        # The ruleset respots balls in the shot it processes, so it gets a copy: the
        # shot as simulated stays in the history, and its copy becomes the next
        # position (as pooltool's ShotMode.exit does with the multisystem).
        refereed = shot.copy()
        self.ruleset.process_and_advance(refereed)
        info = self.ruleset.shot_info
        t3 = time.perf_counter()

        index = len(self.shots)
        header = shot_header(shot, DT, index)
        header["cue"] = stroke.as_json()
        header["result"] = {
            "player": info.player.name,
            "legal": bool(info.legal),
            "reason": str(info.reason),
            "turn_over": bool(info.turn_over),
            "game_over": bool(info.game_over),
            "winner": info.winner.name if info.winner is not None else None,
            "score": self.scores(),
            "potted": get_pocketed_ball_ids_during_shot(shot),
            "next_player": self.ruleset.active_idx,
        }
        header["replay"] = False

        refereed.reset_history()
        refereed.cue.reset_state()
        self.system = refereed
        self.game_over = bool(info.game_over)
        self.winner = header["result"]["winner"]

        timing = {"simulate": t1 - t0, "encode": t2 - t1, "rules": t3 - t2}
        self.shots.append(shot)
        self.headers.append(header)
        self.timings.append(timing)
        return PlayedShot(index=index, header=header, frame=frame, timing=timing)

    def replay(self, index: int) -> tuple[dict[str, Any], System]:
        """The ``shot`` fields of an earlier shot, as originally sent, and the shot

        The frame is not kept (a snooker break is over half a megabyte); encoding the
        stored shot again gives the same bytes.

        Raises:
            ptserver.protocol.ProtocolError: ``not_found`` for an unknown index.
        """
        if not 0 <= index < len(self.shots):
            raise P.ProtocolError(
                P.ErrorCode.NOT_FOUND,
                f"no shot {index}; {len(self.shots)} shot(s) played",
            )
        return {**self.headers[index], "replay": True}, self.shots[index]

    # --------------------------------------------------------------- helpers

    def _check_playing(self) -> None:
        if self.game_over:
            raise P.ProtocolError(P.ErrorCode.NOT_ALLOWED, "the game is over")

    def _ball(self, ball_id: str) -> Ball:
        ball = self.system.balls.get(ball_id)
        if ball is None:
            raise P.ProtocolError(P.ErrorCode.NOT_FOUND, f"no ball '{ball_id}'")
        return ball


# ------------------------------------------------------------------ handlers


def install(server: Server) -> None:
    """Register the game handlers and the welcome fields on ``server``"""
    if server.mode != P.Mode.GAME:
        return
    server.welcome_fields.append(_welcome_fields)
    server.register(P.MsgType.NEW_GAME, _handle_new_game)
    server.register(P.MsgType.PLACE_CUE_BALL, _handle_place_cue_ball)
    server.register(P.MsgType.CALL_SHOT, _handle_call_shot)
    server.register(P.MsgType.SHOOT, _handle_shoot)
    server.register(P.MsgType.REPLAY, _handle_replay)


def current_match(server: Server) -> Match:
    """The running match

    Raises:
        ptserver.protocol.ProtocolError: ``not_allowed`` before ``new_game``.
    """
    match = server.state.get("game")
    if not isinstance(match, Match):
        raise P.ProtocolError(P.ErrorCode.NOT_ALLOWED, "no game yet (new_game first)")
    return match


async def _handle_new_game(conn: Connection, msg: Message) -> None:
    game_type = _enum_field(msg.data, "game_type", _GAME_TYPES, required=True)
    table_name = _enum_field(msg.data, "table", _TABLES, required=False)
    players = _players_field(msg.data)
    enforce_rules = P.optional(msg.data, "enforce_rules", bool, False)
    three_dimensional = P.optional(msg.data, "three_dimensional", bool, False)
    cue_collision = P.optional(msg.data, "cue_collision", bool, True)
    async with _lock(conn.server):
        match = await asyncio.to_thread(
            Match,
            game_type,
            table_name,
            players,
            enforce_rules=enforce_rules,
            three_dimensional=three_dimensional,
            cue_collision=cue_collision,
        )
        conn.server.state["game"] = match
        conn.server.state["shots"] = match.shots
        log.info(
            "new game: %s on %s, players %s, settings %s",
            match.game_type.name,
            match.table_name.name,
            [player.name for player in match.players],
            match.settings,
        )
        await conn.reply(msg, P.make(P.MsgType.STATE, **match.state(with_table=True)))


async def _handle_place_cue_ball(conn: Connection, msg: Message) -> None:
    async with _lock(conn.server):
        match = current_match(conn.server)
        ball_id = P.optional(msg.data, "ball", str, None)
        x, y = _vec2_field(msg.data, "pos")
        ok, reason, pos = match.place_cue_ball(ball_id, x, y)
        await conn.reply(msg, P.make(P.MsgType.ACK, ok=ok, reason=reason, pos=pos))


async def _handle_call_shot(conn: Connection, msg: Message) -> None:
    async with _lock(conn.server):
        match = current_match(conn.server)
        ball_id = P.require(msg.data, "ball", str)
        pocket_id = P.require(msg.data, "pocket", str)
        ok, reason = match.call_shot(ball_id, pocket_id)
        await conn.reply(msg, P.make(P.MsgType.ACK, ok=ok, reason=reason))


async def _handle_shoot(conn: Connection, msg: Message) -> None:
    received = time.perf_counter()
    async with _lock(conn.server):
        match = current_match(conn.server)
        stroke = match.check_stroke(msg.data)
        try:
            played = await _finish_even_if_cancelled(
                asyncio.to_thread(match.play, stroke)
            )
        except asyncio.CancelledError:
            # Still under the game lock: whoever comes next sees the shot saved.
            after = conn.server.state.get(AFTER_LOST_SHOT)
            if after is not None:
                with contextlib.suppress(Exception):
                    await after()
            raise
        await conn.reply(msg, P.make(P.MsgType.SHOT, **played.header), [played.frame])
        played.timing["sent"] = time.perf_counter() - received
        _log_shot(match, played)
        await conn.send(P.make(P.MsgType.STATE, **match.state()))


async def _handle_replay(conn: Connection, msg: Message) -> None:
    async with _lock(conn.server):
        match = current_match(conn.server)
        index = P.require(msg.data, "shot_index", int)
        header, shot = match.replay(index)
        frame = await asyncio.to_thread(encode_shot, shot, DT)
        await conn.reply(msg, P.make(P.MsgType.SHOT, **header), [frame])


async def _finish_even_if_cancelled(work: Coroutine[Any, Any, T]) -> T:
    """Await ``work``; when the caller is cancelled meanwhile, wait for it all the same

    A worker thread cannot be stopped: ``Match.play`` goes on changing the match (system,
    shots, ruleset) after its connection closed. The caller holds the game lock, and must
    keep it until the thread is done, or a resume or the next ``shoot`` would read or play
    the match while the thread changes it. The cancellation is passed on afterwards.
    """
    task = asyncio.ensure_future(work)
    try:
        return await asyncio.shield(task)
    except asyncio.CancelledError:
        log.info("the connection went away during a simulation; finishing it first")
        with contextlib.suppress(Exception):
            await task
        raise


def _lock(server: Server) -> asyncio.Lock:
    """One game message at a time, across connections"""
    lock = server.state.get("game_lock")
    if not isinstance(lock, asyncio.Lock):
        lock = server.state["game_lock"] = asyncio.Lock()
    return lock


def _log_shot(match: Match, played: PlayedShot) -> None:
    t = played.timing
    result = played.header["result"]
    log.info(
        "shot %d (%s): simulate %.1f ms, encode %.1f ms, rules %.1f ms, "
        "sent %.1f ms after shoot; %d events, frame %d bytes; legal %s, potted %s",
        played.index,
        match.game_type.name,
        1000 * t["simulate"],
        1000 * t["encode"],
        1000 * t["rules"],
        1000 * t["sent"],
        len(played.header["events"]),
        len(played.frame),
        result["legal"],
        result["potted"],
    )


# ------------------------------------------------------------------ welcome


def _welcome_fields(conn: Connection) -> dict[str, Any]:
    fields: dict[str, Any] = {
        "game_types": list(_GAME_TYPES),
        "tables": list(_TABLES),
        "game_defaults": _game_defaults(),
        "table_geometries": _table_geometries(),
    }
    match = conn.server.state.get("game")
    if isinstance(match, Match):
        fields.update(
            table=match.table_json,
            ball_set=match.ball_set,
            ball_radius=match.ball_radius,
        )
    return fields


@functools.cache
def _table_geometries() -> dict[str, Any]:
    """Every offered table as a ``TableGeometry``, so Unreal can build any of them
    before ``new_game``"""
    return {
        name: table_geometry(Table.from_table_specs(prebuilt_specs(table)))
        for name, table in _TABLES.items()
    }


@functools.cache
def _game_defaults() -> dict[str, Any]:
    """Per game type: the default table, ball set and ball radius of pooltool's rack"""
    defaults: dict[str, Any] = {}
    for name, game_type in _GAME_TYPES.items():
        table_name = _default_game_type_map[game_type]
        table = Table.from_table_specs(prebuilt_specs(table_name))
        ball = next(iter(get_rack(game_type, table).values()))
        defaults[name] = {
            "table_name": table_name.name,
            "ball_set": ball.ballset.name if ball.ballset is not None else None,
            "ball_radius": float(ball.params.R),
        }
    return defaults


# ------------------------------------------------------------------- warm-up


def warm_up() -> None:
    """Compile pooltool's numba functions before the first shot

    Plays one shot at the first legal target of every game type on its default
    table, and one 3D shot, through :meth:`Match.play` (simulation, trajectory
    encoding, rules). Runs in a worker thread while Unreal loads. numba keeps the
    compiled code in its cache: next to pooltool's sources, or in ``NUMBA_CACHE_DIR``
    if that is set.
    """
    t0 = time.perf_counter()
    log.info(
        "numba warm-up; cache in %s",
        os.environ.get("NUMBA_CACHE_DIR") or "__pycache__ next to pooltool's sources",
    )
    for game_type in GameType:
        _warm_up_shot(game_type, three_dimensional=False)
    _warm_up_shot(GameType.EIGHTBALL, three_dimensional=True)
    # Warm the welcome caches too, so the first welcome is quick.
    _table_geometries()
    _game_defaults()
    log.info("numba warm-up done in %.2f s", time.perf_counter() - t0)


def _warm_up_shot(game_type: GameType, *, three_dimensional: bool) -> None:
    t0 = time.perf_counter()
    try:
        match = Match(
            game_type, enforce_rules=True, three_dimensional=three_dimensional
        )
        cue_ball = match.system.cue.cue_ball_id
        targets = [
            ball_id
            for ball_id in match.ruleset.shot_constraints.hittable
            if ball_id in match.system.balls
        ] or [ball_id for ball_id in match.system.balls if ball_id != cue_ball]
        phi = at_ball(match.system, targets[0])
        match.play(Stroke(V0=3.0, phi=phi, theta=0.0, a=0.0, b=0.0, cue_ball=cue_ball))
    except Exception:
        log.exception("warm-up shot for %s failed", game_type.name)
        return
    log.info(
        "warm-up %s%s: %.2f s",
        game_type.name,
        " (3D)" if three_dimensional else "",
        time.perf_counter() - t0,
    )


# ------------------------------------------------------------ field helpers


def _invalid(message: str) -> P.ProtocolError:
    return P.ProtocolError(P.ErrorCode.INVALID_FIELD, message)


def _enum_field(
    msg: Mapping[str, Any], name: str, members: Mapping[str, Any], *, required: bool
) -> Any:
    value = P.require(msg, name, str) if required else P.optional(msg, name, str, None)
    if value is None:
        return None
    if value not in members:
        raise _invalid(f"unknown {name} '{value}', expected one of {list(members)}")
    return members[value]


def _players_field(msg: Mapping[str, Any]) -> list[str]:
    players = P.optional(msg, "players", list, None)
    if players is None:
        return list(DEFAULT_PLAYERS)
    names: list[str] = []
    for player in players:
        if not isinstance(player, dict):
            raise _invalid("each player must be an object with a 'name'")
        names.append(P.require(player, "name", str))
    return names


def _check_players(game_type: GameType, names: Sequence[str]) -> None:
    if not 1 <= len(names) <= MAX_PLAYERS:
        raise _invalid(f"1 to {MAX_PLAYERS} players, got {len(names)}")
    if any(not name.strip() for name in names):
        raise _invalid("a player name must not be empty")
    if len(set(names)) != len(names):
        raise _invalid("player names must be unique (scores are kept by name)")
    if game_type is GameType.THREECUSHION and len(names) not in (2, 3):
        # pooltool's three-cushion ruleset passes the cue ball between 2 or 3 players
        raise _invalid("three-cushion is played by 2 or 3 players")


def _vec2_field(msg: Mapping[str, Any], name: str) -> tuple[float, float]:
    value = P.require(msg, name, list)
    if len(value) != 2 or not all(_is_number(v) for v in value):
        raise _invalid(f"'{name}' must be [x, y] in metres, got {value!r}")
    return float(value[0]), float(value[1])


def _is_number(value: Any) -> bool:
    return (
        isinstance(value, int | float)
        and not isinstance(value, bool)
        and math.isfinite(value)
    )


def _ball_json(ball: Ball) -> dict[str, Any]:
    return {
        "id": ball.id,
        "pos": _vec(ball.state.rvw[0]),
        "motion": int(ball.state.s),
        "on_table": ball.state.s not in const.out_of_play,
        "radius": float(ball.params.R),
        "ball_set": ball.ballset.name if ball.ballset is not None else None,
    }


def _optional_list(values: Sequence[str] | None) -> list[str] | None:
    return None if values is None else list(values)


def _vec(values: Any) -> list[float]:
    return [float(v) for v in values]


def _semicircle(table: Table) -> tuple[float, float, float]:
    """The D of a snooker table: centre x, y and radius in metres

    Taken from pooltool's own snooker spots (``pooltool.layouts.snooker_color_locs``):
    the brown spot is the centre of the baulk line, green and yellow are where the D
    meets it.
    """
    brown = snooker_color_locs["brown"].relative_to
    green = snooker_color_locs["green"].relative_to
    yellow = snooker_color_locs["yellow"].relative_to
    assert isinstance(brown, tuple)
    assert isinstance(green, tuple)
    assert isinstance(yellow, tuple)
    radius = (yellow[0] - green[0]) / 2 * table.w
    return brown[0] * table.w, brown[1] * table.l, radius


__all__ = [
    "AFTER_LOST_SHOT",
    "DEFAULT_PLAYERS",
    "DT",
    "HEAD_STRING",
    "MAX_PLAYERS",
    "MAX_V0",
    "Match",
    "PlayedShot",
    "Stroke",
    "current_match",
    "install",
    "warm_up",
]
