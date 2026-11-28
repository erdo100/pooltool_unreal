"""Viewer mode: ``pt.show()`` on Unreal.

Owner: package A7. :func:`show` starts a server in this process
(:func:`ptserver.server.serve_in_background`), launches Unreal in viewer mode
(:func:`ptserver.launch.launch_unreal`), waits for its ``hello`` and sends one ``show``
request with every shot: a JSON header per shot and one binary trajectory frame each
(``ue_port/CONTRACT.md``, "show"). It returns when Unreal answers with ``ack`` (the
user closed the viewer) or when Unreal disconnects (the user closed its window).

After an ``ack`` Unreal stays connected, and the next :func:`show` sends its shots to
the same Unreal, the way pooltool's ``ShotViewer`` reuses its window. :func:`close`
ends the session: the server stops, the connection closes and Unreal quits. It runs by
itself when Python exits.
"""

from __future__ import annotations

import asyncio
import atexit
import concurrent.futures
import logging
import math
import subprocess
import threading
import time
from collections.abc import Callable, Iterable, Mapping, Sequence
from os import PathLike
from typing import TYPE_CHECKING, Any, TypeVar

import numpy as np
from websockets.exceptions import ConnectionClosed

import pooltool.constants as const
from pooltool.objects.ball.datatypes import Ball
from pooltool.system.datatypes import MultiSystem, System
from ptserver import geometry, launch
from ptserver import protocol as P
from ptserver.server import BackgroundServer, Connection, Server, serve_in_background
from ptserver.trajectory import (
    DEFAULT_DT,
    FLOATS_PER_SAMPLE,
    BallFlag,
    encode_shot,
    encode_tracks,
    shot_header,
)

if TYPE_CHECKING:
    from pooltool.ani.camera import CameraState

log = logging.getLogger("ptserver.viewer")

T = TypeVar("T")

CONNECT_TIMEOUT = 300.0
"""Seconds Unreal gets from its start to ``hello``. An editor build that compiles
shaders on its first start needs minutes; a packaged game needs seconds."""

QUIT_GRACE = 10.0
"""Seconds Unreal gets to quit by itself once its connection has closed."""

_POLL = 0.25
"""Seconds between checks while waiting, so Ctrl+C gets through on Windows too."""


class _Session:
    """The server, the Unreal process and its connection, kept between shows"""

    def __init__(
        self,
        background: BackgroundServer,
        process: subprocess.Popen[bytes],
        connection: Connection,
    ) -> None:
        self.background = background
        self.process = process
        self.connection = connection

    def alive(self) -> bool:
        return (
            self.process.poll() is None
            and self.connection in self.background.server.connections
        )

    def close(self, grace: float = QUIT_GRACE) -> None:
        _shut_down(self.background, self.process, grace)


_session: _Session | None = None
_lock = threading.Lock()
_atexit_registered = False


def show(
    shot_or_shots: System | MultiSystem | Iterable[System],
    title: str | None = None,
    camera_state: CameraState | Mapping[str, Any] | None = None,
    *,
    parallel: bool = False,
    executable: str | PathLike[str] | None = None,
    project: str | PathLike[str] | None = None,
    extra_args: Sequence[str] = (),
    dt: float = DEFAULT_DT,
    timeout: float = CONNECT_TIMEOUT,
) -> None:
    """Show a ``System`` or ``MultiSystem`` in Unreal; blocks until the user closes it

    The first call starts Unreal; later calls reuse it while it is still connected.

    Args:
        shot_or_shots:
            One shot, or several (a ``MultiSystem`` or any sequence of ``System``).
            A shot that was not simulated is shown standing still.
        title:
            Shown in the viewer. ``None`` is the same as an empty title.
        camera_state:
            The initial camera: a pooltool ``CameraState`` (converted by
            :func:`ptserver.geometry.camera_json`), a protocol ``Camera`` object
            (``position``, ``look_at``, optional ``fov``), or ``None`` for Unreal's
            default view of the table.
        parallel:
            Start in parallel mode, with all shots playing at once.
        executable:
            Unreal's executable; ``POOLTOOL_UNREAL_EXE`` if not given.
        project:
            The ``.uproject`` file for an editor build; ``POOLTOOL_UNREAL_PROJECT``
            if not given.
        extra_args:
            More arguments for Unreal's command line, e.g. ``["-windowed"]``.
        dt:
            Seconds between trajectory samples.
        timeout:
            Seconds Unreal may take from its start to ``hello``.

        ``executable``, ``project`` and ``extra_args`` take effect when Unreal is
        started, not when a running Unreal is reused.

    Raises:
        FileNotFoundError: no Unreal executable given or found.
        TimeoutError: Unreal did not say ``hello`` within ``timeout`` seconds.
        RuntimeError: Unreal exited before it said ``hello``.
        ptserver.protocol.RemoteError: Unreal answered ``show`` with an error.
        TypeError, ValueError: the shots, the camera or ``dt`` are not usable.
    """
    message, frames = show_message(
        shot_or_shots, title, camera_state, parallel=parallel, dt=dt
    )
    with _lock:
        session = _running_session()
        if session is None:
            session = _start_session(executable, project, extra_args, timeout)
        _send_show(session, message, frames)


def show_message(
    shot_or_shots: System | MultiSystem | Iterable[System],
    title: str | None = None,
    camera_state: CameraState | Mapping[str, Any] | None = None,
    *,
    parallel: bool = False,
    dt: float = DEFAULT_DT,
) -> tuple[dict[str, Any], list[bytes]]:
    """The ``show`` request (without ``id``) and its trajectory frames, one per shot

    Takes the same arguments as :func:`show`.
    """
    if not (isinstance(dt, (int, float)) and math.isfinite(dt) and dt > 0):
        raise ValueError(f"dt must be a positive number of seconds, got {dt!r}")
    shots = _shot_list(shot_or_shots)
    camera = _camera(camera_state)
    headers: list[dict[str, Any]] = []
    frames: list[bytes] = []
    for index, system in enumerate(shots):
        header = shot_header(system, dt=dt, index=index)
        header["table"] = geometry.table_geometry(system.table)
        header["balls"] = [_shot_ball(ball) for ball in system.balls.values()]
        headers.append(header)
        frames.append(
            encode_shot(system, dt) if system.simulated else _still_frame(system, dt)
        )
    message = P.make(
        P.MsgType.SHOW,
        title="" if title is None else str(title),
        camera=camera,
        parallel=bool(parallel),
        shots=headers,
    )
    return message, frames


def close() -> None:
    """End the viewer session: the server stops and Unreal quits

    Runs by itself when Python exits. The next :func:`show` starts Unreal again.
    """
    global _session
    with _lock:
        session, _session = _session, None
    if session is not None:
        session.close()


def install(server: Server) -> None:
    """Viewer mode needs no handlers for Unreal's requests so far"""


def _shot_list(shot_or_shots: System | MultiSystem | Iterable[System]) -> list[System]:
    if isinstance(shot_or_shots, System):
        return [shot_or_shots]
    try:
        shots = list(shot_or_shots)
    except TypeError:
        raise TypeError(
            "expected a System, a MultiSystem or a sequence of System, got "
            f"{type(shot_or_shots).__name__}"
        ) from None
    if not shots:
        raise ValueError("nothing to show: no shots given")
    for shot in shots:
        if not isinstance(shot, System):
            raise TypeError(f"expected System objects, got {type(shot).__name__}")
    return shots


def _shot_ball(ball: Ball) -> dict[str, Any]:
    """A protocol ``ShotBall``"""
    return {
        "id": ball.id,
        "radius": float(ball.params.R),
        "ball_set": ball.ballset.name if ball.ballset is not None else None,
    }


def _still_frame(system: System, dt: float) -> bytes:
    """A trajectory frame for a shot that was not simulated: every ball stands still

    Each ball has two samples at ``t = 0``, the fewest the frame format expects.
    """
    tracks: dict[str, np.ndarray] = {}
    flags: dict[str, int] = {}
    for ball_id, ball in system.balls.items():
        sample = np.zeros(FLOATS_PER_SAMPLE, dtype=np.float32)
        sample[1:4] = ball.state.rvw[0]
        sample[4] = 1.0  # the identity rotation
        tracks[ball_id] = np.vstack([sample, sample])
        # A ball already pocketed or off the table stays hidden (BallFlag.ABSENT).
        if ball.state.s == const.pocketed:
            flags[ball_id] = BallFlag.POCKETED | BallFlag.ABSENT
        elif ball.state.s == const.off_table:
            flags[ball_id] = BallFlag.ABSENT
        else:
            flags[ball_id] = 0
    return encode_tracks(tracks, dt, flags)


def _camera(
    camera_state: CameraState | Mapping[str, Any] | None,
) -> dict[str, Any] | None:
    """The ``camera`` field of ``show``"""
    if camera_state is None:
        return None
    if not isinstance(camera_state, Mapping):
        return geometry.camera_json(camera_state)
    camera = dict(camera_state)
    for key in ("position", "look_at"):
        value = camera_state.get(key)
        if not (
            isinstance(value, Sequence)
            and len(value) == 3
            and all(_is_finite_number(x) for x in value)
        ):
            raise ValueError(f"camera {key!r} must be three numbers, got {value!r}")
        camera[key] = [float(x) for x in value]
    fov = camera_state.get("fov")
    if fov is not None:
        if not (_is_finite_number(fov) and 0 < fov < 180):
            raise ValueError(f"camera 'fov' must be in (0, 180) degrees, got {fov!r}")
        camera["fov"] = float(fov)
    return camera


def _is_finite_number(value: Any) -> bool:
    return (
        isinstance(value, (int, float))
        and not isinstance(value, bool)
        and math.isfinite(value)
    )


def _running_session() -> _Session | None:
    """The session of an Unreal that is still connected, else ``None``"""
    global _session
    if _session is not None and not _session.alive():
        log.info("the Unreal viewer is gone; starting a new one")
        session, _session = _session, None
        session.close()
    return _session


def _start_session(
    executable: str | PathLike[str] | None,
    project: str | PathLike[str] | None,
    extra_args: Sequence[str],
    timeout: float,
) -> _Session:
    """Start the server and Unreal, and wait for Unreal's ``hello``"""
    global _session, _atexit_registered
    launch.unreal_executable(executable)  # a clear error before anything starts
    background = serve_in_background(P.Mode.VIEWER)
    process: subprocess.Popen[bytes] | None = None
    try:
        process = launch.launch_unreal(
            background.url,
            P.Mode.VIEWER,
            executable=executable,
            project=project,
            extra_args=extra_args,
        )
        connection = _wait_for_hello(background, process, timeout)
    except BaseException:
        _shut_down(background, process, grace=0.0)
        raise
    _session = _Session(background, process, connection)
    if not _atexit_registered:
        atexit.register(close)
        _atexit_registered = True
    return _session


def _wait_for_hello(
    background: BackgroundServer, process: subprocess.Popen[bytes], timeout: float
) -> Connection:
    """Wait until Unreal said ``hello`` in viewer mode (the server rejects any other
    mode), and fail early if Unreal exits first"""
    deadline = time.monotonic() + timeout

    def check() -> None:
        code = process.poll()
        if code is not None:
            raise RuntimeError(
                f"Unreal exited with code {code} before it said hello in viewer mode"
            )
        if time.monotonic() > deadline:
            raise TimeoutError(
                f"Unreal did not say hello in viewer mode within {timeout:g} s"
            )

    future = asyncio.run_coroutine_threadsafe(
        background.server.wait_for_client(), background.loop
    )
    try:
        return _wait(future, check)
    finally:
        future.cancel()


def _send_show(session: _Session, message: dict[str, Any], frames: list[bytes]) -> None:
    """Send ``show`` and wait for the ``ack``, or for Unreal to disconnect"""
    global _session
    future = asyncio.run_coroutine_threadsafe(
        session.connection.request(message, frames), session.background.loop
    )
    try:
        _wait(future)
    except ConnectionClosed:
        log.info("Unreal closed the connection; the viewer session ends")
        _session = None
        session.close()
    except P.RemoteError:
        raise  # Unreal refused this show but stays connected for the next one
    except BaseException:
        future.cancel()
        _session = None
        session.close()
        raise


def _wait(
    future: concurrent.futures.Future[T], check: Callable[[], None] | None = None
) -> T:
    """The result of ``future``, calling ``check`` (which may raise) while waiting"""
    while True:
        try:
            return future.result(_POLL)
        except concurrent.futures.TimeoutError:
            if check is not None:
                check()


def _shut_down(
    background: BackgroundServer,
    process: subprocess.Popen[bytes] | None,
    grace: float,
) -> None:
    """Stop the server (the connection closes, so Unreal quits); after ``grace``
    seconds, kill an Unreal that is still running"""
    try:
        background.stop()
    finally:
        if process is not None:
            try:
                process.wait(grace)
            except subprocess.TimeoutExpired:
                if grace > 0:
                    log.warning("Unreal did not quit within %g s; killing it", grace)
                process.kill()
                process.wait()


__all__ = ["CONNECT_TIMEOUT", "QUIT_GRACE", "close", "install", "show", "show_message"]
