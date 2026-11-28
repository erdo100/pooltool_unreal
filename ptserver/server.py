"""The WebSocket server core: bind, accept, read, dispatch, answer.

The server knows the envelope of protocol v1 (``ue_port/CONTRACT.md``) and nothing
about billiards. Handler modules add the message types: each has an
``install(server)`` function that calls :meth:`Server.register` (and may add to
:attr:`Server.welcome_fields`). :data:`INSTALLERS` lists them; a listed module that does
not exist yet is skipped.

Per connection, incoming requests are handled one after another, in the order they
arrive, so a ``shoot`` never overtakes the ``place_cue_ball`` before it. Answers to
requests the server itself sent (``show``, ``render_frames``) are matched by ``re``
while a handler waits for them, so a handler may await :meth:`Connection.request`.
"""

from __future__ import annotations

import argparse
import asyncio
import contextlib
import importlib
import itertools
import logging
import os
import re
import sys
import threading
import time
from collections.abc import (
    AsyncIterator,
    Awaitable,
    Callable,
    Coroutine,
    Mapping,
    Sequence,
)
from importlib.metadata import PackageNotFoundError, version
from pathlib import Path
from typing import Any, TypeVar, final

from websockets.asyncio.server import ServerConnection, serve
from websockets.exceptions import ConnectionClosed

import ptserver
from ptserver import protocol as P

log = logging.getLogger("ptserver")

T = TypeVar("T")

INSTALLERS: tuple[str, ...] = (
    "ptserver.game",
    "ptserver.session",
    "ptserver.viewer",
    "ptserver.frames",
)
"""Modules whose ``install(server)`` adds handlers, called in this order."""

BLAS_THREAD_VARIABLES = (
    "OPENBLAS_NUM_THREADS",
    "MKL_NUM_THREADS",
    "OMP_NUM_THREADS",
    "NUMEXPR_NUM_THREADS",
)

NUMBA_CACHE_ROOM = 160
"""Characters numba's cache adds below ``NUMBA_CACHE_DIR``: a folder per source tree
and the file names of pooltool's longest functions plus a temporary suffix (133 + 21
measured with pooltool 0.6.0). Windows refuses longer paths than 259 characters unless
long paths are enabled, and numba then fails the compilation itself, not just the
caching."""

_main_started: float | None = None
"""``time.perf_counter()`` when :func:`main` started, for the start-up log lines."""


class Message:
    """A received message: the decoded JSON object and the binary messages after it"""

    __slots__ = ("binaries", "data")

    def __init__(self, data: dict[str, Any], binaries: Sequence[bytes] = ()) -> None:
        self.data = data
        self.binaries = list(binaries)

    @property
    def type(self) -> str:
        return self.data[P.TYPE]

    @property
    def id(self) -> int | None:
        return self.data.get(P.ID)

    @property
    def re(self) -> int | None:
        return self.data.get(P.RE)

    def __getitem__(self, key: str) -> Any:
        return self.data[key]

    def get(self, key: str, default: Any = None) -> Any:
        return self.data.get(key, default)

    def __repr__(self) -> str:
        return f"Message({self.data!r}, binaries={len(self.binaries)})"


Handler = Callable[["Connection", Message], Awaitable[None]]
"""Answers one message type. Raise :class:`ptserver.protocol.ProtocolError` to answer
with an ``error``; any other exception is answered with ``error`` code ``internal``."""

WelcomeFields = Callable[["Connection"], Mapping[str, Any]]
"""Adds fields to ``welcome``; called once per connection after a valid ``hello``."""


class Connection:
    """One connected Unreal client"""

    _counter = itertools.count(1)

    def __init__(self, server: Server, ws: ServerConnection) -> None:
        self.server = server
        self.ws = ws
        self.number = next(Connection._counter)
        self.mode: str | None = None
        """Set from ``hello``; ``None`` until then."""
        self.client = ""
        """The ``client`` text from ``hello``."""
        self.state: dict[str, Any] = {}
        """Scratch space for handlers, per connection. Server-wide state goes into
        :attr:`Server.state`."""
        self.welcomed = asyncio.Event()
        self._owes_ready = False
        self._send_lock = asyncio.Lock()
        self._request_ids = itertools.count(1)
        self._pending: dict[int, asyncio.Queue[Message | BaseException]] = {}

    async def send(
        self, msg: Mapping[str, Any], binaries: Sequence[bytes] = ()
    ) -> None:
        """Send a message, then its binary messages, with nothing in between"""
        data = dict(msg)
        if binaries:
            data[P.BINARY_FOLLOWS] = len(binaries)
        text = P.encode(data)
        async with self._send_lock:
            await self.ws.send(text)
            for blob in binaries:
                await self.ws.send(bytes(blob))

    async def reply(
        self,
        request: Message,
        msg: Mapping[str, Any],
        binaries: Sequence[bytes] = (),
    ) -> None:
        """Send ``msg`` as the answer to ``request`` (sets ``re``)"""
        data = dict(msg)
        if request.id is not None:
            data[P.RE] = request.id
        await self.send(data, binaries)

    async def send_error(self, code: str, message: str, re: int | None = None) -> None:
        await self.send(P.error(code, scrub_paths(message), re))

    async def request(
        self,
        msg: Mapping[str, Any],
        binaries: Sequence[bytes] = (),
        timeout: float | None = None,
    ) -> Message:
        """Send a request to Unreal and wait for the message that answers it

        For an answer in several parts (``more: true``), use :meth:`request_parts`.

        Raises:
            ptserver.protocol.RemoteError: Unreal answered with ``error``.
            TimeoutError: no answer within ``timeout`` seconds.
            ConnectionClosed: the connection closed before the answer came.
        """
        request_id, parts = await self._send_request(msg, binaries)
        try:
            return await self._next_part(parts, timeout)
        finally:
            self._pending.pop(request_id, None)

    async def request_parts(
        self,
        msg: Mapping[str, Any],
        binaries: Sequence[bytes] = (),
        timeout: float | None = None,
    ) -> AsyncIterator[Message]:
        """Send a request and yield each part of the answer, up to the one without
        ``more: true``. ``timeout`` applies to each part.

        Raises:
            The same as :meth:`request`.
        """
        request_id, parts = await self._send_request(msg, binaries)
        try:
            while True:
                part = await self._next_part(parts, timeout)
                yield part
                if not part.get(P.MORE, False):
                    return
        finally:
            self._pending.pop(request_id, None)

    async def _send_request(
        self, msg: Mapping[str, Any], binaries: Sequence[bytes]
    ) -> tuple[int, asyncio.Queue[Message | BaseException]]:
        request_id = next(self._request_ids)
        parts: asyncio.Queue[Message | BaseException] = asyncio.Queue()
        self._pending[request_id] = parts
        try:
            await self.send({**msg, P.ID: request_id}, binaries)
        except BaseException:
            self._pending.pop(request_id, None)
            raise
        return request_id, parts

    @staticmethod
    async def _next_part(
        parts: asyncio.Queue[Message | BaseException], timeout: float | None
    ) -> Message:
        part = await asyncio.wait_for(parts.get(), timeout)
        if isinstance(part, BaseException):
            raise part
        if part.type == P.MsgType.ERROR:
            raise P.RemoteError(part.get("code", ""), part.get("message", ""))
        return part

    async def _receive(self) -> Message | None:
        """Read one message and the binary messages it announces"""
        frame = await self.ws.recv()
        if isinstance(frame, bytes):
            await self.send_error(
                P.ErrorCode.BAD_MESSAGE, "binary message without a header announcing it"
            )
            return None
        try:
            data = P.decode(frame)
        except P.ProtocolError as exc:
            await self.send_error(exc.code, exc.message)
            return None
        binaries: list[bytes] = []
        for _ in range(data.get(P.BINARY_FOLLOWS, 0)):
            blob = await self.ws.recv()
            if not isinstance(blob, bytes):
                await self.send_error(
                    P.ErrorCode.BAD_MESSAGE,
                    f"'{data[P.TYPE]}' announced binary messages, got text",
                    data.get(P.ID),
                )
                return None
            binaries.append(blob)
        return Message(data, binaries)

    def _resolve(self, msg: Message) -> None:
        """Hand an answer to the request waiting for it, or drop it with a warning"""
        parts = self._pending.get(msg.re) if msg.re is not None else None
        if parts is None:
            log.warning("dropping an answer nobody waits for: %s", msg)
            return
        parts.put_nowait(msg)

    def _fail_pending(self, exc: BaseException) -> None:
        for parts in self._pending.values():
            parts.put_nowait(exc)


class Server:
    """The ptserver WebSocket server on 127.0.0.1

    Args:
        mode: The mode this server runs in (``game``, ``viewer`` or ``export``);
            ``hello`` must name the same mode.
        port: 0 (the default) lets the system choose a free port.
        warmup: Run in a worker thread once the server listens (numba compilation).
            Until it returns, ``welcome`` says ``ready: false``; afterwards each
            welcomed connection gets one ``ready`` message.
        once: Stop the server when the first welcomed client disconnects.
        install: Call the ``install`` function of every module in
            :data:`INSTALLERS`.
    """

    def __init__(
        self,
        mode: str = P.Mode.GAME,
        *,
        port: int = 0,
        warmup: Callable[[], object] | None = None,
        once: bool = False,
        install: bool = True,
    ) -> None:
        if mode not in P.MODES:
            raise ValueError(
                f"unknown mode {mode!r}, expected one of {sorted(P.MODES)}"
            )
        self.mode = mode
        self.requested_port = port
        self.port: int | None = None
        self.once = once
        self.state: dict[str, Any] = {}
        """Server-wide scratch space for handlers (game, session)."""
        self.handlers: dict[str, Handler] = {}
        self.welcome_fields: list[WelcomeFields] = []
        self.connections: set[Connection] = set()
        self._warmup = warmup
        self._ready: asyncio.Event | None = None
        self._stopped: asyncio.Event | None = None
        self._client_arrived: asyncio.Condition | None = None
        self._ws_server: Any = None
        self._warmup_task: asyncio.Task[None] | None = None
        self.register(P.MsgType.HELLO, _hello)
        if install:
            install_handlers(self)

    @property
    def url(self) -> str:
        if self.port is None:
            raise RuntimeError("the server is not listening yet")
        return f"ws://{P.HOST}:{self.port}"

    @property
    def ready(self) -> bool:
        return self._ready is not None and self._ready.is_set()

    @property
    def addresses(self) -> list[tuple[str, int]]:
        """``(host, port)`` of every listening socket: only 127.0.0.1"""
        if self._ws_server is None:
            return []
        return [tuple(sock.getsockname()[:2]) for sock in self._ws_server.sockets]

    def register(
        self, message_type: str, handler: Handler, *, replace: bool = False
    ) -> None:
        """Make ``handler`` answer messages of ``message_type``

        Raises:
            ValueError: a handler for this type exists and ``replace`` is False.
        """
        if message_type in self.handlers and not replace:
            raise ValueError(f"a handler for '{message_type}' is already registered")
        self.handlers[message_type] = handler

    async def start(self) -> int:
        """Listen on 127.0.0.1 and start the warm-up; returns the port"""
        self._ready = asyncio.Event()
        self._stopped = asyncio.Event()
        self._client_arrived = asyncio.Condition()
        self._ws_server = await serve(
            self._handle,
            P.HOST,
            self.requested_port,
            max_size=P.MAX_MESSAGE_BYTES,
            compression=None,
            ping_interval=None,
            process_request=_refuse_browsers,
        )
        self.port = int(self._ws_server.sockets[0].getsockname()[1])
        if self._warmup is None:
            self._ready.set()
        else:
            self._warmup_task = asyncio.create_task(self._run_warmup(self._warmup))
        log.info("listening on %s (mode %s)", self.url, self.mode)
        return self.port

    async def wait_stopped(self) -> None:
        assert self._stopped is not None, "start() first"
        await self._stopped.wait()

    async def stop(self) -> None:
        if self._ws_server is not None:
            self._ws_server.close()
            await self._ws_server.wait_closed()
        if self._stopped is not None:
            self._stopped.set()

    async def wait_for_client(self) -> Connection:
        """Wait until a client has been welcomed; returns the newest one"""
        assert self._client_arrived is not None, "start() first"
        async with self._client_arrived:
            await self._client_arrived.wait_for(
                lambda: any(c.welcomed.is_set() for c in self.connections)
            )
            welcomed = [c for c in self.connections if c.welcomed.is_set()]
            return max(welcomed, key=lambda c: c.number)

    async def broadcast(self, msg: Mapping[str, Any]) -> None:
        """Send ``msg`` to every welcomed connection"""
        for conn in list(self.connections):
            if conn.welcomed.is_set():
                try:
                    await conn.send(msg)
                except ConnectionClosed:
                    pass

    async def _run_warmup(self, warmup: Callable[[], object]) -> None:
        assert self._ready is not None
        started = time.perf_counter()
        try:
            await asyncio.to_thread(warmup)
        except Exception:
            log.exception("warm-up failed; serving without it")
        self._ready.set()
        since_main = (
            ""
            if _main_started is None
            else f", {time.perf_counter() - _main_started:.2f} s after start"
        )
        log.info(
            "ready: warm-up took %.2f s%s", time.perf_counter() - started, since_main
        )
        for conn in list(self.connections):
            await self._send_ready_if_owed(conn)

    async def _send_ready_if_owed(self, conn: Connection) -> None:
        """Send ``ready`` once to a client that was welcomed with ``ready: false``"""
        if conn._owes_ready and self.ready and conn.welcomed.is_set():
            conn._owes_ready = False
            try:
                await conn.send(P.make(P.MsgType.READY))
            except ConnectionClosed:
                pass

    async def _handle(self, ws: ServerConnection) -> None:
        conn = Connection(self, ws)
        self.connections.add(conn)
        queue: asyncio.Queue[Message | None] = asyncio.Queue()
        worker = asyncio.create_task(self._work(conn, queue))
        try:
            while True:
                msg = await conn._receive()
                if msg is None:
                    continue
                if msg.re is not None:
                    # Answers go to the request that waits for them, never to a handler.
                    conn._resolve(msg)
                    continue
                await queue.put(msg)
        except ConnectionClosed as exc:
            conn._fail_pending(exc)
        finally:
            await queue.put(None)
            worker.cancel()
            self.connections.discard(conn)
            if self.once and conn.welcomed.is_set():
                log.info("client left and --once is set; stopping")
                asyncio.get_running_loop().create_task(self.stop())

    async def _work(
        self, conn: Connection, queue: asyncio.Queue[Message | None]
    ) -> None:
        while (msg := await queue.get()) is not None:
            await self._dispatch(conn, msg)

    async def _dispatch(self, conn: Connection, msg: Message) -> None:
        if msg.type == P.MsgType.ERROR:
            log.warning("client error: %s", msg.data)
            return
        handler = self.handlers.get(msg.type)
        try:
            if conn.mode is None and msg.type != P.MsgType.HELLO:
                raise P.ProtocolError(
                    P.ErrorCode.NOT_ALLOWED, f"'{msg.type}' before 'hello'"
                )
            if handler is None:
                raise P.ProtocolError(
                    P.ErrorCode.UNKNOWN_TYPE, f"unknown message type '{msg.type}'"
                )
            await handler(conn, msg)
        except P.ProtocolError as exc:
            await conn.send_error(exc.code, exc.message, msg.id)
        except ConnectionClosed:
            raise
        except Exception as exc:
            log.exception("handler for '%s' failed", msg.type)
            await conn.send_error(
                P.ErrorCode.INTERNAL, f"{type(exc).__name__}: {exc}", msg.id
            )

    def _welcome(self, conn: Connection) -> dict[str, Any]:
        fields: dict[str, Any] = {
            "protocol": P.PROTOCOL_VERSION,
            "pooltool_version": _pooltool_version(),
            "ptserver_version": ptserver.__version__,
            "mode": self.mode,
            "ready": self.ready,
            "game_types": [],
            "tables": [],
            "table": None,
            "ball_set": None,
            "ball_radius": None,
        }
        for extra in self.welcome_fields:
            fields.update(extra(conn))
        return fields


async def _hello(conn: Connection, msg: Message) -> None:
    if conn.mode is not None:
        raise P.ProtocolError(P.ErrorCode.NOT_ALLOWED, "'hello' was already sent")
    protocol = P.require(msg.data, "protocol", int)
    if protocol != P.PROTOCOL_VERSION:
        await conn.send_error(
            P.ErrorCode.PROTOCOL_MISMATCH,
            f"server speaks protocol {P.PROTOCOL_VERSION}, client {protocol}",
            msg.id,
        )
        await conn.ws.close()
        return
    mode = P.require(msg.data, "mode", str)
    if mode not in P.MODES:
        raise P.ProtocolError(P.ErrorCode.INVALID_FIELD, f"unknown mode '{mode}'")
    if mode != conn.server.mode:
        raise P.ProtocolError(
            P.ErrorCode.NOT_ALLOWED,
            f"this server runs in mode '{conn.server.mode}', not '{mode}'",
        )
    # Every field is checked and the welcome built before the connection counts as greeted:
    # a hello that fails here leaves it as it was, so the client may say hello again.
    client = P.optional(msg.data, "client", str, "")
    conn.mode = mode
    try:
        welcome = conn.server._welcome(conn)
    except BaseException:
        conn.mode = None
        raise
    conn.client = client
    conn._owes_ready = not welcome["ready"]
    await conn.reply(msg, P.make(P.MsgType.WELCOME, **welcome))
    conn.welcomed.set()
    await conn.server._send_ready_if_owed(conn)
    arrived = conn.server._client_arrived
    if arrived is not None:
        async with arrived:
            arrived.notify_all()


def install_handlers(server: Server, modules: Sequence[str] = INSTALLERS) -> None:
    """Call ``install(server)`` of each module that exists

    A module that is missing is skipped; an import error inside an existing module is
    not hidden.
    """
    for name in modules:
        try:
            module = importlib.import_module(name)
        except ModuleNotFoundError as exc:
            if exc.name == name:
                continue
            raise
        install = getattr(module, "install", None)
        if install is not None:
            install(server)


def _pooltool_version() -> str:
    try:
        return version("pooltool-billiards")
    except PackageNotFoundError:
        return "unknown"


def is_browser_origin(origin: str | None) -> bool:
    """Whether an ``Origin`` header comes from a web page

    Browsers send ``Origin`` with every WebSocket handshake, as ``scheme://host[:port]``
    or ``null``, and a page cannot leave it out; CORS does not apply to WebSockets, so
    binding to 127.0.0.1 alone lets any page the user opens reach this server. Unreal's
    client sends no scheme (libwebsockets puts the bare address there) and Python clients
    send none at all.

    Unreal's libwebsockets client, though, sends ``http://127.0.0.1``, which a page served
    from that address would send too; so Unreal also sends
    :data:`ptserver.protocol.CLIENT_HEADER`, which no page can (:func:`_refuse_browsers`).
    """
    if origin is None:
        return False
    value = origin.strip().lower()
    return value == "null" or "://" in value


def _refuse_browsers(connection: ServerConnection, request: Any) -> Any:
    """``process_request`` of :func:`serve`: answer 403 to a handshake from a web page

    A handshake with a browser's ``Origin`` passes only with the client header Unreal
    sends: the browser's WebSocket API cannot add headers to a handshake.
    """
    origin = request.headers.get("Origin")
    if is_browser_origin(origin) and request.headers.get(P.CLIENT_HEADER) is None:
        log.warning("refused a WebSocket handshake from a web page (Origin %r)", origin)
        return connection.respond(403, "ptserver serves the local Unreal game only\n")
    return None


def _home_variants() -> list[str]:
    home = os.path.expanduser("~")
    if not home or home == "~":
        return []
    variants = {home, home.replace("\\", "/"), home.replace("\\", "\\\\")}
    return sorted((v for v in variants if len(v) > 3), key=len, reverse=True)


def scrub_paths(message: str) -> str:
    """``message`` without the user's home folder (it names the user): ``~`` instead

    Error messages go to the client; the full text stays in the server's log.
    """
    for home in _home_variants():
        if sys.platform == "win32":
            message = re.sub(re.escape(home), "~", message, flags=re.IGNORECASE)
        else:
            message = message.replace(home, "~")
    return message


@final
class BackgroundServer:
    """A server on its own event loop in a daemon thread, for scripts

    Viewer and export mode use it: the script keeps running synchronously while the
    server talks to Unreal. Use as a context manager, or call :meth:`stop`.
    """

    def __init__(self, server: Server) -> None:
        self.server = server
        self.loop = asyncio.new_event_loop()
        self._thread = threading.Thread(
            target=self.loop.run_forever, name="ptserver", daemon=True
        )
        self._thread.start()
        self.port: int = self.run(server.start())

    @property
    def url(self) -> str:
        return self.server.url

    def run(self, coro: Coroutine[Any, Any, T], timeout: float | None = None) -> T:
        """Run ``coro`` on the server's loop and return its result"""
        return asyncio.run_coroutine_threadsafe(coro, self.loop).result(timeout)

    def wait_for_client(self, timeout: float | None = None) -> Connection:
        """Block until Unreal has connected and been welcomed"""
        return self.run(self.server.wait_for_client(), timeout)

    def stop(self) -> None:
        if not self.loop.is_running():
            return
        self.run(self.server.stop(), timeout=10)
        self.loop.call_soon_threadsafe(self.loop.stop)
        self._thread.join(timeout=10)
        self.loop.close()

    def __enter__(self) -> BackgroundServer:
        return self

    def __exit__(self, *exc: object) -> None:
        self.stop()


def serve_in_background(
    mode: str = P.Mode.VIEWER,
    *,
    port: int = 0,
    warmup: Callable[[], object] | None = None,
    install: bool = True,
) -> BackgroundServer:
    """Start a server in this process, on a background thread, and return when it
    listens"""
    return BackgroundServer(Server(mode, port=port, warmup=warmup, install=install))


def limit_blas_threads() -> None:
    """One thread for numpy's math libraries, unless the caller chose otherwise

    Takes effect only before numpy is imported, so ``python -m ptserver`` calls it
    first.
    """
    for name in BLAS_THREAD_VARIABLES:
        os.environ.setdefault(name, "1")


CONFIG_DIR_ENV = "POOLTOOL_CONFIG_DIR"
"""Where pooltool keeps its settings (``pooltool/config/paths.py``)."""


def default_config_dir() -> Path:
    """The game server's own pooltool settings folder, next to its saved games

    ``%LOCALAPPDATA%/pooltool_unreal/pooltool_config`` on Windows, else
    ``$XDG_DATA_HOME/pooltool_unreal/pooltool_config``.
    """
    if sys.platform == "win32":
        base = Path(os.environ.get("LOCALAPPDATA") or Path.home() / "AppData" / "Local")
    else:
        base = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share")
    return base / "pooltool_unreal" / "pooltool_config"


def isolate_pooltool_config() -> str:
    """Give pooltool a settings folder of its own unless the caller chose one

    Without it pooltool uses the shared ``~/.config/pooltool``: Match creates the default
    resolver on every game and moves a ``resolver.yaml`` of another version aside, so the
    game and another pooltool on the machine would overwrite each other's physics
    settings, and the game's physics would follow a user's personal resolver. Takes
    effect only before pooltool is imported, so :func:`main` calls it first. Returns the
    folder in use.
    """
    if not os.environ.get(CONFIG_DIR_ENV):
        os.environ[CONFIG_DIR_ENV] = str(default_config_dir())
    return os.environ[CONFIG_DIR_ENV]


def check_numba_cache_dir() -> str | None:
    """Warn if ``NUMBA_CACHE_DIR`` is too deep for numba's file names on Windows

    Returns the warning, or ``None`` if there is nothing to warn about.
    """
    cache_dir = os.environ.get("NUMBA_CACHE_DIR")
    if not cache_dir or sys.platform != "win32" or _long_paths_enabled():
        return None
    length = len(os.path.abspath(cache_dir))
    if length + NUMBA_CACHE_ROOM <= 259:
        return None
    warning = (
        f"NUMBA_CACHE_DIR is {length} characters long; numba's cache adds about "
        f"{NUMBA_CACHE_ROOM}, beyond Windows' 259 without long paths, so compiling "
        f"pooltool will fail. Use a folder of at most {259 - NUMBA_CACHE_ROOM} "
        "characters."
    )
    log.warning(warning)
    return warning


def _long_paths_enabled() -> bool:
    if sys.platform != "win32":
        return True
    import winreg

    try:
        with winreg.OpenKey(
            winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Control\FileSystem"
        ) as key:
            return winreg.QueryValueEx(key, "LongPathsEnabled")[0] == 1
    except OSError:
        return False


def _parse_args(argv: Sequence[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        prog="python -m ptserver",
        description="pooltool game server for the Unreal front end (protocol v1)",
    )
    parser.add_argument("--port", type=int, default=0, help="0 picks a free port")
    parser.add_argument("--mode", choices=sorted(P.MODES), default=P.Mode.GAME)
    parser.add_argument(
        "--once",
        action="store_true",
        help="exit when the first client that said hello disconnects",
    )
    parser.add_argument(
        "--no-warmup", action="store_true", help="skip the numba warm-up"
    )
    parser.add_argument(
        "--numba-cache-dir",
        help="where numba keeps compiled code (sets NUMBA_CACHE_DIR); by default "
        "NUMBA_CACHE_DIR if set, else next to pooltool's sources",
    )
    parser.add_argument(
        "--session-dir",
        help="folder for saved games (sets POOLTOOL_SESSION_DIR); an empty value "
        "switches saving off; by default POOLTOOL_SESSION_DIR if set, else "
        "%%LOCALAPPDATA%%/pooltool_unreal/sessions",
    )
    parser.add_argument("--log-level", default="INFO")
    parser.add_argument(
        "--log-file",
        help="append the log and any stray output to this file instead of stderr; "
        "use it when nobody reads stderr, since a full pipe stops the server",
    )
    return parser.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    """Entry point of ``python -m ptserver``

    Prints ``PTSERVER_PORT=<n>`` as the only line on stdout once the server listens;
    everything else goes to stderr, or to ``--log-file``. Nothing here may import
    numpy or numba before the thread limits and the numba cache folder are set.
    """
    global _main_started
    started = _main_started = time.perf_counter()
    limit_blas_threads()
    args = _parse_args(argv)
    if "pooltool.config.paths" in sys.modules:
        # Too late to choose the folder (a script imported pooltool first): say so.
        log.warning(
            "pooltool was imported before ptserver.main; its settings folder stays"
        )
    else:
        isolate_pooltool_config()
    if args.numba_cache_dir:
        os.environ["NUMBA_CACHE_DIR"] = args.numba_cache_dir
    if args.session_dir is not None:
        # Read by ptserver.session (SESSION_DIR_ENV) when a game starts
        os.environ["POOLTOOL_SESSION_DIR"] = args.session_dir
    port_out = sys.stdout

    async def run() -> None:
        server = Server(args.mode, port=args.port, warmup=warmup, once=args.once)
        port = await server.start()
        port_out.write(f"{P.PORT_LINE_PREFIX}{port}\n")
        port_out.flush()
        log.info("port line sent %.2f s after start", time.perf_counter() - started)
        await server.wait_stopped()

    stderr = sys.stderr
    with contextlib.ExitStack() as stack:
        if args.log_file:
            # Line-buffered, so the file is current while the server runs.
            sys.stderr = stack.enter_context(
                open(args.log_file, "a", encoding="utf-8", buffering=1)
            )
        sys.stdout = sys.stderr
        logging.basicConfig(
            level=args.log_level.upper(),
            stream=sys.stderr,
            format="%(asctime)s ptserver %(levelname)s %(message)s",
        )
        check_numba_cache_dir()
        warmup = None if args.no_warmup else _default_warmup()
        try:
            asyncio.run(run())
        except KeyboardInterrupt:
            pass
        finally:
            logging.shutdown()
            sys.stdout = sys.stderr = stderr
    return 0


def _default_warmup() -> Callable[[], object] | None:
    try:
        from ptserver import game
    except ModuleNotFoundError as exc:
        if exc.name == "ptserver.game":
            return None
        raise
    return getattr(game, "warm_up", None)


__all__ = [
    "INSTALLERS",
    "BackgroundServer",
    "Connection",
    "Handler",
    "Message",
    "Server",
    "WelcomeFields",
    "check_numba_cache_dir",
    "default_config_dir",
    "install_handlers",
    "is_browser_origin",
    "isolate_pooltool_config",
    "limit_blas_threads",
    "main",
    "scrub_paths",
    "serve_in_background",
]
