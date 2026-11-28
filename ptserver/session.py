"""Shot history, persistence, resume after a server restart, ``replay`` and error safety

Owner: package A6. It builds on A2's game (:mod:`ptserver.game`) without editing it: the
game handlers are wrapped through the server's registry, and a small interception of
:meth:`Connection.reply` lets a handler's answer wait until the session is on disk.

**Shot history.** The played shots live in the running :class:`~ptserver.game.Match`
(``match.shots``, ``System`` objects as simulated); :func:`history` hands them out as a
pooltool ``MultiSystem``. ``replay`` (``shot_index``) sends shot N again with a freshly
encoded frame.

**Persistence.** A game is a *session* with an id. Its folder
(``<session dir>/<id>/``) holds

* ``initial.msgpack``: the rack as dealt (most racks are random);
* ``session.json``: the game's parameters, the strokes of every shot and the hand
  placements and calls made before each shot (the *journal*);
* ``shot_00000.msgpack`` and so on: each shot as simulated, in pooltool's own
  serialization (``System.save``), loadable with :func:`load_history`.

The files are written *before* the answer that reports the change is sent, so Unreal
never holds a shot the folder does not. Files are replaced atomically (written to a
temporary name, then renamed).

**Resume.** ``hello`` may carry ``session`` (an id). The server then rebuilds the game
from its folder: it plays the journal again through :class:`~ptserver.game.Match`
(the saved rack is the start, and pooltool's simulation is deterministic, so this reproduces the rulesets' internal
state exactly, which no serialization of a ruleset would promise), checks the last shot
against the saved file, and answers ``welcome`` followed by a ``state`` event carrying
the table. Both carry ``session`` and ``resumed``.

**Errors.** The server core answers malformed input (``bad_message``, ``unknown_type``,
``not_allowed`` before ``hello``, ...) and any exception of a handler (``internal``)
and keeps running. This module adds what the core cannot know: when ``shoot`` fails
inside ``simulate`` or the rules, the game is put back exactly as it was before the
shot, so the same shot can be sent again; a failure to write the session never fails
the game; a damaged session folder answers ``internal`` on ``hello`` and the server
carries on. SIGINT, SIGTERM and (Windows) Ctrl+Break stop the server cleanly: connections
close, the session is written once more, the process exits 0.

The session folder is, in this order: ``Server.state["session_dir"]``, the environment
variable ``POOLTOOL_SESSION_DIR`` (an empty value switches persistence off), then
``%LOCALAPPDATA%\\pooltool_unreal\\sessions`` (``~/.local/share/pooltool_unreal/sessions``
elsewhere). ``python -m ptserver --session-dir DIR ...`` sets it from the command
line.
"""

from __future__ import annotations

import asyncio
import contextlib
import copy
import json
import logging
import os
import re
import secrets
import signal
import sys
import threading
import time
from collections.abc import AsyncIterator, Awaitable, Callable, Mapping
from dataclasses import dataclass, field
from importlib.metadata import PackageNotFoundError, version
from pathlib import Path
from typing import Any, Final

import numpy as np
from websockets.exceptions import ConnectionClosed

import ptserver
from pooltool.game.datatypes import GameType
from pooltool.objects.table.collection import TableName
from pooltool.system.datatypes import MultiSystem, System
from ptserver import protocol as P
from ptserver.game import (
    AFTER_LOST_SHOT,
    DT,
    Match,
    Stroke,
    current_match,
)
from ptserver.game import (
    _lock as game_lock,  # pyright: ignore[reportPrivateUsage]
)
from ptserver.server import Connection, Message, Server
from ptserver.trajectory import encode_shot

log = logging.getLogger("ptserver")

SESSION_DIR_ENV: Final = "POOLTOOL_SESSION_DIR"
"""Names the session folder; empty switches persistence off."""

FORMAT: Final = 1
"""``format`` of ``session.json``. Another number is refused, not converted."""

SESSION_FILE: Final = "session.json"
INITIAL_FILE: Final = "initial.msgpack"

_ID_PATTERN: Final = re.compile(r"[A-Za-z0-9_-]{1,64}")
"""What a session id may look like: it becomes a folder name, so no separators."""

_VERIFY_ATOL: Final = 1e-9
"""How far a replayed last shot may differ from its saved file before it is logged."""


# --------------------------------------------------------------- the session


@dataclass
class Session:
    """One game's record on disk"""

    id: str
    game: dict[str, Any]
    """``game_type``, ``table``, ``players`` and the three settings: what
    :class:`~ptserver.game.Match` is built from."""
    ops: list[dict[str, Any]] = field(default_factory=list)
    """Hand placements and calls, each with the ``shot`` it was made before."""
    saved_shots: int = 0
    """How many ``shot_NNNNN.msgpack`` files exist."""
    created: float = field(default_factory=time.time)
    failed: bool = False
    """The last write failed; the next one tries again from ``saved_shots``."""
    initial: System | None = None
    """The rack as dealt (pooltool deals most racks at random, so a game cannot be
    rebuilt from its parameters alone). Written once, as ``initial.msgpack``; ``None``
    once it is on disk."""

    @classmethod
    def of(cls, session_id: str, match: Match) -> Session:
        return cls(
            id=session_id,
            initial=match.system.copy(),
            game={
                "game_type": match.game_type.name,
                "table": match.table_name.name,
                "players": [player.name for player in match.players],
                **match.settings,
            },
        )

    def note_place(self, shot: int, ball: str, pos: list[float]) -> None:
        """Remember a hand placement, after every earlier one

        Each is kept in its order: a resume replays them through
        :meth:`~ptserver.game.Match.place_cue_ball`, which checks overlaps again, so
        dropping an earlier placement of the same ball could make a later placement of
        another ball onto the spot it left fail on replay (the journal stays small).
        """
        self.ops.append({"op": "place", "shot": shot, "ball": ball, "pos": pos})

    def note_call(self, shot: int, ball: str, pocket: str) -> None:
        self.ops = [
            op for op in self.ops if not (op["op"] == "call" and op["shot"] == shot)
        ]
        self.ops.append({"op": "call", "shot": shot, "ball": ball, "pocket": pocket})

    def document(self, match: Match) -> dict[str, Any]:
        """The ``session.json`` contents for the current state of ``match``"""
        return {
            "format": FORMAT,
            "id": self.id,
            "created": self.created,
            "updated": time.time(),
            "pooltool_version": _pooltool_version(),
            "ptserver_version": ptserver.__version__,
            "game": self.game,
            "ops": self.ops,
            "strokes": [header["cue"] for header in match.headers],
            "game_over": match.game_over,
        }


def session_dir(server: Server | None = None) -> Path | None:
    """The folder sessions are kept in, or ``None`` if persistence is switched off"""
    if server is not None and "session_dir" in server.state:
        chosen = server.state["session_dir"]
        return Path(chosen) if chosen else None
    env = os.environ.get(SESSION_DIR_ENV)
    if env is not None:
        return Path(env) if env else None
    if sys.platform == "win32":
        base = Path(os.environ.get("LOCALAPPDATA") or Path.home() / "AppData" / "Local")
    else:
        base = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share")
    return base / "pooltool_unreal" / "sessions"


def new_session_id() -> str:
    """A sortable, unguessable-enough id such as ``20261128-153012-9f3a1c``"""
    return f"{time.strftime('%Y%m%d-%H%M%S')}-{secrets.token_hex(3)}"


def check_session_id(value: Any) -> str:
    """``value`` as a session id

    Raises:
        ptserver.protocol.ProtocolError: ``invalid_field`` if it is not a string of
            letters, digits, ``_`` and ``-`` (it names a folder).
    """
    if not isinstance(value, str) or _ID_PATTERN.fullmatch(value) is None:
        raise P.ProtocolError(
            P.ErrorCode.INVALID_FIELD,
            "'session' must be 1 to 64 letters, digits, '_' or '-'",
        )
    return value


def list_sessions(root: Path) -> list[dict[str, Any]]:
    """The sessions in ``root``, newest first: ``id``, ``updated``, ``game_type``,
    ``players``, ``shots``. Unreadable folders are skipped."""
    found: list[dict[str, Any]] = []
    if not root.is_dir():
        return found
    for folder in root.iterdir():
        try:
            doc = json.loads((folder / SESSION_FILE).read_text(encoding="utf-8"))
            found.append(
                {
                    "id": doc["id"],
                    "updated": doc["updated"],
                    "game_type": doc["game"]["game_type"],
                    "players": doc["game"]["players"],
                    "shots": len(doc["strokes"]),
                }
            )
        except (OSError, ValueError, KeyError, TypeError):
            continue
    return sorted(found, key=lambda entry: entry["updated"], reverse=True)


def history(match: Match) -> MultiSystem:
    """The shots played so far as pooltool's :class:`MultiSystem`, in order

    The systems are the match's own (not copies).
    """
    shots = MultiSystem()
    shots.extend(list(match.shots))
    return shots


def load_history(root: Path, session_id: str) -> MultiSystem:
    """The saved shots of a session as a :class:`MultiSystem`, for ``pt.show`` or
    analysis

    Raises:
        FileNotFoundError: no such session.
    """
    folder = root / check_session_id(session_id)
    if not folder.is_dir():
        raise FileNotFoundError(folder)
    shots = MultiSystem()
    shots.extend(
        [System.load(path) for path in sorted(folder.glob("shot_?????.msgpack"))]
    )
    return shots


# ------------------------------------------------------------------- writing


def _write_session(
    folder: Path, session: Session, document: dict[str, Any], shots: list[System]
) -> None:
    """Write the shot files that are missing, then ``session.json``, atomically

    Blocking; runs in a worker thread. The JSON goes last, so it never names a shot
    whose file is not there.
    """
    folder.mkdir(parents=True, exist_ok=True)
    if session.initial is not None:
        temporary = folder / "initial.tmp.msgpack"
        session.initial.save(temporary)
        os.replace(temporary, folder / INITIAL_FILE)
    for index in range(session.saved_shots, len(shots)):
        final = folder / f"shot_{index:05d}.msgpack"
        temporary = folder / f"shot_{index:05d}.tmp.msgpack"
        shots[index].save(temporary)
        os.replace(temporary, final)
    text = json.dumps(document, separators=(",", ":"), allow_nan=False)
    temporary = folder / f"{SESSION_FILE}.tmp"
    temporary.write_text(text, encoding="utf-8")
    os.replace(temporary, folder / SESSION_FILE)


async def save(server: Server) -> bool:
    """Write the current session to disk; ``False`` if that failed or is off

    A failure is logged and never raised: a game must not stop because the disk is
    full. The caller holds the game lock (or is the only one talking to the game).
    """
    session = server.state.get("session")
    match = server.state.get("game")
    root = session_dir(server)
    if root is None or not isinstance(session, Session) or not isinstance(match, Match):
        return False
    # Everything the worker thread needs is taken here, on the loop, in one piece.
    document = session.document(match)
    shots = list(match.shots)
    started = time.perf_counter()
    try:
        await asyncio.to_thread(
            _write_session, root / session.id, session, document, shots
        )
    except Exception:
        session.failed = True
        log.exception("could not save session %s in %s", session.id, root)
        return False
    session.saved_shots = len(shots)
    session.initial = None
    session.failed = False
    log.debug(
        "saved session %s: %d shot(s) in %.1f ms",
        session.id,
        len(shots),
        1000 * (time.perf_counter() - started),
    )
    return True


# ------------------------------------------------------------------- reading


def load_match(root: Path, session_id: str) -> tuple[Session, Match]:
    """Rebuild a game from its session folder

    Blocking (it simulates every shot again); call it in a worker thread.

    Raises:
        ptserver.protocol.ProtocolError: ``not_found`` if there is no such session,
            ``internal`` if it cannot be read or does not replay.
    """
    check_session_id(session_id)
    path = root / session_id / SESSION_FILE
    try:
        document = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError as exc:
        # The folder stays in the log: it names the user, and the client cannot use it.
        log.info("no session '%s' in %s", session_id, root)
        raise P.ProtocolError(
            P.ErrorCode.NOT_FOUND, f"no session '{session_id}' on this server"
        ) from exc
    except (OSError, ValueError) as exc:
        raise _damaged(session_id, f"cannot read {SESSION_FILE}: {exc}") from exc
    try:
        return _rebuild(root, session_id, document)
    except P.ProtocolError:
        raise
    except Exception as exc:
        raise _damaged(session_id, f"{type(exc).__name__}: {exc}") from exc


def _damaged(session_id: str, why: str) -> P.ProtocolError:
    return P.ProtocolError(
        P.ErrorCode.INTERNAL, f"session '{session_id}' cannot be resumed: {why}"
    )


def _rebuild(
    root: Path, session_id: str, document: Mapping[str, Any]
) -> tuple[Session, Match]:
    if document.get("format") != FORMAT:
        raise ValueError(f"format {document.get('format')!r}, expected {FORMAT}")
    if document["id"] != session_id:
        raise ValueError(f"the file belongs to session '{document['id']}'")
    game = document["game"]
    match = Match(
        GameType[game["game_type"]],
        TableName[game["table"]],
        list(game["players"]),
        enforce_rules=game["enforce_rules"],
        three_dimensional=game["three_dimensional"],
        cue_collision=game["cue_collision"],
    )
    match.system = System.load(root / session_id / INITIAL_FILE)
    ops: list[dict[str, Any]] = list(document["ops"])
    strokes: list[dict[str, Any]] = list(document["strokes"])
    for shot in range(len(strokes) + 1):
        for op in ops:
            if op["shot"] == shot:
                _apply(match, op)
        if shot < len(strokes):
            match.play(Stroke(**strokes[shot]))
    # The log before the crash was shown already; the next ``state`` is what is new.
    match._log_sent = len(match.ruleset.log.msgs)  # pyright: ignore[reportPrivateUsage]
    session = Session(
        id=session_id,
        game=game,
        ops=ops,
        # Shot files are written before session.json, so after a failed write there may be
        # a file for a shot the journal does not have; the next save rewrites it.
        saved_shots=min(_count_shot_files(root / session_id), len(strokes)),
        created=float(document["created"]),
    )
    _verify_last_shot(root / session_id, match)
    return session, match


def _apply(match: Match, op: Mapping[str, Any]) -> None:
    if op["op"] == "place":
        x, y = op["pos"]
        ok, reason, _ = match.place_cue_ball(op["ball"], x, y)
        if not ok:
            raise ValueError(f"placing '{op['ball']}' no longer works: {reason}")
    elif op["op"] == "call":
        ok, reason = match.call_shot(op["ball"], op["pocket"])
        if not ok:
            raise ValueError(f"the call of '{op['ball']}' no longer works: {reason}")
    else:
        raise ValueError(f"unknown journal entry {op['op']!r}")


def _count_shot_files(folder: Path) -> int:
    count = 0
    while (folder / f"shot_{count:05d}.msgpack").is_file():
        count += 1
    return count


def _verify_last_shot(folder: Path, match: Match) -> None:
    """Log (never fail) if the replayed last shot ends elsewhere than the saved one"""
    if not match.shots:
        return
    index = len(match.shots) - 1
    path = folder / f"shot_{index:05d}.msgpack"
    if not path.is_file():
        log.warning(
            "session %s: no saved file for shot %d to check", folder.name, index
        )
        return
    try:
        saved = System.load(path)
        replayed = match.shots[index]
        worst = max(
            float(np.max(np.abs(saved.balls[ball_id].state.rvw - ball.state.rvw)))
            for ball_id, ball in replayed.balls.items()
        )
    except Exception:
        log.exception("session %s: could not compare shot %d", folder.name, index)
        return
    if worst > _VERIFY_ATOL:
        log.warning(
            "session %s: replayed shot %d differs from its file by %.3g; "
            "pooltool's physics changed since it was played",
            folder.name,
            index,
            worst,
        )


# ------------------------------------------------------------------ handlers


Handler = Callable[[Connection, Message], Awaitable[None]]
Hook = Callable[[dict[str, Any]], Awaitable[dict[str, Any]]]


@contextlib.asynccontextmanager
async def _intercepting(conn: Connection, hook: Hook) -> AsyncIterator[None]:
    """Run ``hook`` on every answer ``conn.reply`` sends until the block ends

    Requests of one connection are handled one at a time, so nothing else replies on
    ``conn`` meanwhile.
    """
    original = conn.reply

    async def reply(request: Message, msg: Mapping[str, Any], binaries=()) -> None:
        await original(request, await hook(dict(msg)), binaries)

    setattr(conn, "reply", reply)  # noqa: B010
    try:
        yield
    finally:
        with contextlib.suppress(AttributeError):
            delattr(conn, "reply")


def install(server: Server) -> None:
    """Wrap the game's handlers so the session follows the game, take over ``replay``,
    and arrange the clean shutdown

    Only in game mode. ``ptserver.game`` is installed first; a handler it did not
    register is left alone.
    """
    if server.mode != P.Mode.GAME:
        return
    server.welcome_fields.append(_welcome_fields)
    wrappers: dict[str, Callable[[Server, Handler], Handler]] = {
        P.MsgType.HELLO: _wrap_hello,
        P.MsgType.NEW_GAME: _wrap_new_game,
        P.MsgType.PLACE_CUE_BALL: _wrap_place,
        P.MsgType.CALL_SHOT: _wrap_call,
        P.MsgType.SHOOT: _wrap_shoot,
    }
    for message_type, wrap in wrappers.items():
        existing = server.handlers.get(message_type)
        if existing is not None:
            server.register(message_type, wrap(server, existing), replace=True)
    server.register(P.MsgType.REPLAY, _handle_replay, replace=True)

    async def save_lost_shot() -> None:
        await save(server)

    server.state[AFTER_LOST_SHOT] = save_lost_shot
    _install_shutdown(server)


def _welcome_fields(conn: Connection) -> dict[str, Any]:
    session = conn.server.state.get("session")
    return {
        "session": session.id if isinstance(session, Session) else None,
        "resumed": bool(conn.state.get("resumed", False)),
    }


def _wrap_hello(server: Server, inner: Handler) -> Handler:
    async def hello(conn: Connection, msg: Message) -> None:
        wanted = msg.get("session")
        valid = (
            wanted is not None
            and conn.mode is None
            and msg.get("protocol") == P.PROTOCOL_VERSION
            and msg.get("mode") == server.mode
        )
        if not valid:
            if wanted is not None and conn.mode is None:
                check_session_id(wanted)  # a bad id is an error even when hello fails
            await inner(conn, msg)
            return
        wanted = check_session_id(wanted)
        async with game_lock(server):
            current = server.state.get("session")
            if not (isinstance(current, Session) and current.id == wanted):
                await _resume(server, wanted)
        conn.state["resumed"] = True
        await inner(conn, msg)
        match = current_match(server)
        await conn.send(
            P.make(
                P.MsgType.STATE,
                **match.state(with_table=True),
                session=wanted,
                resumed=True,
            )
        )

    return hello


async def _resume(server: Server, session_id: str) -> None:
    root = session_dir(server)
    if root is None:
        raise P.ProtocolError(
            P.ErrorCode.NOT_FOUND, "sessions are switched off on this server"
        )
    started = time.perf_counter()
    session, match = await asyncio.to_thread(load_match, root, session_id)
    server.state["game"] = match
    server.state["shots"] = match.shots
    server.state["session"] = session
    log.info(
        "resumed session %s: %s, %d shot(s) replayed in %.2f s",
        session_id,
        match.game_type.name,
        len(match.shots),
        time.perf_counter() - started,
    )


def _wrap_new_game(server: Server, inner: Handler) -> Handler:
    async def new_game(conn: Connection, msg: Message) -> None:
        async def hook(out: dict[str, Any]) -> dict[str, Any]:
            if out.get(P.TYPE) != P.MsgType.STATE:
                return out
            # The game is installed in server.state by now; the answer waits for the
            # session folder, so a restart right after it can resume.
            session = Session.of(new_session_id(), current_match(server))
            server.state["session"] = session
            await save(server)
            return {**out, "session": session.id}

        async with _intercepting(conn, hook):
            await inner(conn, msg)

    return new_game


def _wrap_place(server: Server, inner: Handler) -> Handler:
    async def place(conn: Connection, msg: Message) -> None:
        async def hook(out: dict[str, Any]) -> dict[str, Any]:
            session = server.state.get("session")
            placed = out.get(P.TYPE) == P.MsgType.ACK and out.get("ok") is True
            if placed and isinstance(session, Session):
                match = current_match(server)
                ball = msg.get("ball") or match.system.cue.cue_ball_id
                x, y = msg["pos"]
                session.note_place(len(match.shots), ball, [x, y])
                await save(server)
            return out

        async with _intercepting(conn, hook):
            await inner(conn, msg)

    return place


def _wrap_call(server: Server, inner: Handler) -> Handler:
    async def call(conn: Connection, msg: Message) -> None:
        async def hook(out: dict[str, Any]) -> dict[str, Any]:
            session = server.state.get("session")
            called = out.get(P.TYPE) == P.MsgType.ACK and out.get("ok") is True
            if called and isinstance(session, Session):
                match = current_match(server)
                session.note_call(len(match.shots), msg["ball"], msg["pocket"])
                await save(server)
            return out

        async with _intercepting(conn, hook):
            await inner(conn, msg)

    return call


@dataclass
class _Snapshot:
    """What a failed ``shoot`` must put back"""

    match: Match
    ruleset: Any
    shots: int
    game_over: bool
    winner: str | None

    @classmethod
    def take(cls, match: Match) -> _Snapshot:
        return cls(
            match,
            copy.deepcopy(match.ruleset),
            len(match.shots),
            match.game_over,
            match.winner,
        )

    def restore(self) -> None:
        match = self.match
        match.ruleset = self.ruleset
        del match.shots[self.shots :]
        del match.headers[self.shots :]
        del match.timings[self.shots :]
        match.game_over = self.game_over
        match.winner = self.winner


def _wrap_shoot(server: Server, inner: Handler) -> Handler:
    async def shoot(conn: Connection, msg: Message) -> None:
        match = server.state.get("game")
        snapshot = _Snapshot.take(match) if isinstance(match, Match) else None
        answered = False

        async def hook(out: dict[str, Any]) -> dict[str, Any]:
            nonlocal answered
            if out.get(P.TYPE) == P.MsgType.SHOT:
                # Written before the shot is sent: what Unreal has seen is on disk.
                await save(server)
                answered = True
            return out

        try:
            async with _intercepting(conn, hook):
                await inner(conn, msg)
        except (P.ProtocolError, ConnectionClosed, asyncio.CancelledError):
            # A cancelled shoot (its connection went away) was saved by the game handler
            # under the game lock, once its simulation finished (AFTER_LOST_SHOT).
            raise
        except Exception:
            if snapshot is not None and not answered:
                log.exception("shoot failed; the game is back as it was before it")
                snapshot.restore()
            raise

    return shoot


async def _handle_replay(conn: Connection, msg: Message) -> None:
    """Send shot ``shot_index`` again, with its frame and ``replay: true``"""
    async with game_lock(conn.server):
        match = current_match(conn.server)
        index = P.require(msg.data, "shot_index", int)
        header, shot = match.replay(index)
        frame = await asyncio.to_thread(encode_shot, shot, DT)
        await conn.reply(msg, P.make(P.MsgType.SHOT, **header), [frame])


# ----------------------------------------------------------------- shutdown


def _install_shutdown(server: Server) -> None:
    """Stop cleanly on SIGINT, SIGTERM and Ctrl+Break once the server listens

    The server's own ``stop`` closes the listener and every connection; here it also
    writes the session one last time. Only on the main thread (a server run by
    :func:`~ptserver.server.serve_in_background` is stopped by its owner).
    """
    start = server.start
    stop = server.stop

    async def start_and_listen_for_signals() -> int:
        port = await start()
        _handle_signals(server)
        return port

    async def save_and_stop() -> None:
        # Under the game lock: a shoot whose connection closed still finishes its
        # simulation (game._finish_even_if_cancelled), and the session must be written
        # after it, not halfway through its changes.
        async with game_lock(server):
            await save(server)
        await stop()

    server.start = start_and_listen_for_signals  # type: ignore[method-assign]
    server.stop = save_and_stop  # type: ignore[method-assign]


def _handle_signals(server: Server) -> None:
    if threading.current_thread() is not threading.main_thread():
        return
    loop = asyncio.get_running_loop()
    names = ("SIGINT", "SIGTERM", "SIGBREAK")
    numbers = [getattr(signal, name) for name in names if hasattr(signal, name)]

    def request_stop(number: int, _frame: object) -> None:
        # Back to the default so a second signal still kills a stuck server.
        for other in numbers:
            with contextlib.suppress(ValueError, OSError):
                signal.signal(other, signal.SIG_DFL)
        log.info("signal %s: stopping", signal.Signals(number).name)
        loop.call_soon_threadsafe(lambda: loop.create_task(server.stop()))

    for number in numbers:
        with contextlib.suppress(ValueError, OSError):
            signal.signal(number, request_stop)


def _pooltool_version() -> str:
    try:
        return version("pooltool-billiards")
    except PackageNotFoundError:
        return "unknown"


__all__ = [
    "FORMAT",
    "SESSION_DIR_ENV",
    "SESSION_FILE",
    "Session",
    "check_session_id",
    "history",
    "install",
    "list_sessions",
    "load_history",
    "load_match",
    "new_session_id",
    "save",
    "session_dir",
]
