"""Frame export: Unreal renders a shot offscreen, Python stores the images.

Owner: package A8. :func:`render` is the Unreal counterpart of
``pooltool.ani.image.image_stack``; :func:`export_frames` is the counterpart of
``save_images``. The images go through pooltool's existing writers
(``pooltool.ani.image.io``) and its gif writer.

Flow (``ue_port/CONTRACT.md`` 3.4, "Export"): :func:`render` starts the server in this
process (``serve_in_background("export")``), launches Unreal with ``-PtMode=export``,
sends ``render_frames`` with the shot's trajectory frame, and stacks the image frames
that come back in ``frames`` parts. :func:`export_frames` then writes the stack.

Binary image frame (``ue_port/CONTRACT.md``, "Binary image frame"), little-endian::

    header  20 bytes   magic "PTIM", uint16 version (1), uint16 channels (1 or 3),
                       uint32 width, uint32 height, uint32 frame index
    pixels  height x width x channels uint8, top row first, RGB order
"""

from __future__ import annotations

import asyncio
import gc
import math
import os
import struct
import subprocess
import tempfile
import time
from collections.abc import Sequence
from pathlib import Path
from typing import Any

import numpy as np
from numpy.typing import NDArray
from websockets.exceptions import ConnectionClosed

from ptserver import protocol as P
from ptserver.geometry import camera_json, table_geometry
from ptserver.launch import launch_unreal
from ptserver.server import BackgroundServer, Connection, Server, serve_in_background
from ptserver.trajectory import DEFAULT_DT, decode_shot, encode_shot, shot_header

IMAGE_MAGIC = b"PTIM"
IMAGE_FORMAT_VERSION = 1
IMAGE_HEADER = struct.Struct("<4sHHIII")

FORMATS = ("zip", "dir", "hdf5", "npy", "gzip", "gif")
"""Storage formats of :func:`export_frames`, all through pooltool's own writers."""


def encode_image(pixels: NDArray[np.uint8], index: int) -> bytes:
    """Encode one image, shape ``(height, width)`` or ``(height, width, 1 or 3)``"""
    image = np.ascontiguousarray(pixels, dtype=np.uint8)
    if image.ndim == 2:
        image = image[:, :, None]
    if image.ndim != 3 or image.shape[2] not in (1, 3):
        raise ValueError(f"image must be (h, w), (h, w, 1) or (h, w, 3): {image.shape}")
    height, width, channels = image.shape
    header = IMAGE_HEADER.pack(
        IMAGE_MAGIC, IMAGE_FORMAT_VERSION, channels, width, height, index
    )
    return header + image.tobytes()


def decode_image(data: bytes) -> tuple[int, NDArray[np.uint8]]:
    """Decode one image frame into ``(frame index, pixels (h, w, channels))``"""
    if len(data) < IMAGE_HEADER.size:
        raise ValueError(f"image frame of {len(data)} bytes has no header")
    magic, version, channels, width, height, index = IMAGE_HEADER.unpack_from(data)
    if magic != IMAGE_MAGIC:
        raise ValueError(f"not an image frame: magic {magic!r}")
    if version != IMAGE_FORMAT_VERSION:
        raise ValueError(f"image format version {version} is not supported")
    size = width * height * channels
    if len(data) != IMAGE_HEADER.size + size:
        raise ValueError(f"image frame has {len(data)} bytes, expected header + {size}")
    pixels = np.frombuffer(data, dtype=np.uint8, offset=IMAGE_HEADER.size)
    return index, pixels.reshape(height, width, channels).copy()


def expected_frame_count(t_end: float, fps: float) -> int:
    """How many frames ``render_frames`` answers with: ``floor(t_end * fps) + 1``

    ``t_end`` is the end of playback (``ue_port/CONTRACT.md`` 4.3), the largest sample
    time of any ball. The tiny offset keeps a ``t_end`` that is an exact multiple of
    the frame time from losing its last frame to float rounding.
    """
    if not (fps > 0 and math.isfinite(fps)):
        raise ValueError(f"fps must be positive, got {fps!r}")
    return math.floor(t_end * fps + 1e-9) + 1


def render(
    system: Any,
    size: tuple[int, int] = (230, 144),
    fps: float = 30.0,
    camera_state: Any = None,
    gray: bool = False,
    *,
    hud: bool = False,
    executable: str | os.PathLike[str] | None = None,
    project: str | os.PathLike[str] | None = None,
    extra_args: Sequence[str] = (),
    connect_timeout: float = 120.0,
    part_timeout: float = 120.0,
    dt: float = DEFAULT_DT,
) -> NDArray[np.uint8]:
    """Render a shot in Unreal; same arguments and result as ``image_stack``

    Starts a server in this process, launches Unreal in export mode, sends one
    ``render_frames`` request and stacks the image frames of the answer. Unreal quits
    when the server stops, which happens before this returns.

    Args:
        system: A simulated system. It is not modified.
        size: ``(width, height)`` in pixels, like ``image_stack``.
        fps: Frames per simulated second; frame ``i`` shows ``t = i / fps``.
        camera_state: A pooltool ``CameraState``, or ``None`` for Unreal's default.
        gray: One channel per pixel instead of three.
        hud: Draw the HUD into the frames.
        executable, project, extra_args: See :func:`ptserver.launch.launch_unreal`.
        connect_timeout: Seconds Unreal has to start and say ``hello``.
        part_timeout: Seconds Unreal may take for each part of its answer.
        dt: Sample spacing of the trajectory frame sent to Unreal.

    Returns:
        ``(N, height, width, 3)`` uint8, RGB, top row first; for ``gray`` the shape is
        ``(N, height, width)``, as ``image_stack`` returns it.

    Raises:
        ValueError: a bad argument, a system that was not simulated, or an answer
            that does not match the request (frame count, size, channels, indices).
        TimeoutError: Unreal did not connect, or stalled.
        RuntimeError: Unreal exited or closed the connection early.
        ptserver.protocol.RemoteError: Unreal answered with ``error``.
    """
    width, height = (int(v) for v in size)
    if width < 1 or height < 1:
        raise ValueError(f"size must be positive, got {size!r}")
    trajectory = encode_shot(system, dt=dt)
    t_end = max(
        (
            float(track.samples[-1, 0])
            for track in decode_shot(trajectory).balls.values()
        ),
        default=0.0,
    )
    count = expected_frame_count(t_end, fps)

    request = P.make(
        P.MsgType.RENDER_FRAMES,
        shot=_shot_with_scene(system, dt),
        width=width,
        height=height,
        fps=float(fps),
        camera=camera_json(camera_state),
        gray=bool(gray),
        hud=bool(hud),
    )

    with serve_in_background(P.Mode.EXPORT) as background:
        process = launch_unreal(
            background.url,
            P.Mode.EXPORT,
            executable=executable,
            project=project,
            extra_args=extra_args,
        )
        try:
            connection = _wait_for_unreal(background, process, connect_timeout)
            stack = background.run(
                _collect(
                    connection,
                    request,
                    trajectory,
                    (count, height, width, 1 if gray else 3),
                    part_timeout,
                    process,
                )
            )
        finally:
            background.stop()
            _stop_process(process)
    return stack[..., 0] if gray else stack


def export_frames(
    system: Any,
    path: str | os.PathLike[str],
    fmt: str,
    size: tuple[int, int] = (230, 144),
    fps: float = 30.0,
    camera: Any = None,
    gray: bool = False,
    *,
    hud: bool = False,
    ext: str = "png",
    prefix: str = "shot",
    executable: str | os.PathLike[str] | None = None,
    project: str | os.PathLike[str] | None = None,
    extra_args: Sequence[str] = (),
    connect_timeout: float = 120.0,
    part_timeout: float = 120.0,
) -> Path:
    """Render a shot in Unreal and store the frames in one of pooltool's formats

    The counterpart of ``pooltool.ani.image.save_images``, with Unreal as the
    renderer. ``size``, ``fps``, ``camera`` (a pooltool ``CameraState``) and ``gray``
    are as in :func:`render`, which does the rendering.

    Args:
        path: Where to write. ``zip`` needs a ``.zip`` name and ``gif`` a ``.gif``
            name; ``dir`` is a directory; ``npy`` gets ``.npy`` appended by numpy if
            it is missing.
        fmt: One of :data:`FORMATS`: ``zip`` (images in a zip archive), ``dir``
            (images in a directory), ``hdf5``, ``npy``, ``gzip`` (a gzip of the raw
            array, shape not stored), ``gif``.
        ext: Image type inside ``zip`` and ``dir`` (and the gif frames): ``png`` or
            ``jpg`` (lossy).
        prefix: File name prefix of the images in ``zip`` and ``dir``.

    Returns:
        ``path`` as a ``Path`` (for ``npy`` the name numpy wrote).
    """
    _check_format(fmt, path, ext)
    stack = render(
        system,
        size,
        fps,
        camera,
        gray,
        hud=hud,
        executable=executable,
        project=project,
        extra_args=extra_args,
        connect_timeout=connect_timeout,
        part_timeout=part_timeout,
    )
    return write_images(stack, path, fmt, fps=fps, ext=ext, prefix=prefix)


def write_images(
    images: NDArray[np.uint8],
    path: str | os.PathLike[str],
    fmt: str,
    *,
    fps: float = 30.0,
    ext: str = "png",
    prefix: str = "shot",
) -> Path:
    """Write an image stack with pooltool's writers (``pooltool.ani.image.io``)

    ``images`` is ``(N, h, w, 3)`` or, gray, ``(N, h, w)``; see :func:`export_frames`
    for the formats.
    """
    _check_format(fmt, path, ext)
    out = Path(path)
    images = np.ascontiguousarray(images, dtype=np.uint8)
    if images.ndim not in (3, 4) or images.shape[0] < 1:
        raise ValueError(f"expected a stack of images, got shape {images.shape}")
    # Imported here, not at the top: until A1 decouples Panda3D, importing the writers'
    # package imports Panda3D, which this module must not need.
    from pooltool.ani.image import gif
    from pooltool.ani.image.io import (
        GzipArrayImages,
        HDF5Images,
        ImageZip,
        NpyImages,
    )

    if fmt == "zip":
        ImageZip(out, ext, prefix=prefix, compress=True).save(images)
    elif fmt == "dir":
        ImageZip(out, ext, prefix=prefix, compress=False).save(images)
    elif fmt == "hdf5":
        HDF5Images(out).save(images)
    elif fmt == "npy":
        NpyImages(out).save(images)
        if out.suffix != ".npy":
            out = out.with_name(out.name + ".npy")
    elif fmt == "gzip":
        GzipArrayImages(out).save(images)
    else:
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
            frames = ImageZip(Path(tmp) / "frames", ext, prefix=prefix, compress=False)
            frames.save(images)
            gif(frames.paths, out, fps)
            # pooltool's gif() leaves the frame files open until collected
            gc.collect()
    return out


def install(server: Server) -> None:
    """Export mode needs no handlers for Unreal's requests so far"""


def _check_format(fmt: str, path: str | os.PathLike[str], ext: str) -> None:
    if fmt not in FORMATS:
        raise ValueError(f"unknown format {fmt!r}, expected one of {list(FORMATS)}")
    if fmt == "zip" and Path(path).suffix != ".zip":
        raise ValueError(f"{path} must end with .zip for the zip format")
    if fmt == "gif" and Path(path).suffix != ".gif":
        raise ValueError(f"{path} must end with .gif for the gif format")
    if ext not in ("png", "jpg"):
        raise ValueError(f"unknown image type {ext!r}, expected png or jpg")


def _shot_with_scene(system: Any, dt: float) -> dict[str, Any]:
    """The ``ShotHeader`` of ``render_frames``: events, table and balls"""
    header = shot_header(system, dt=dt, index=0)
    header["table"] = table_geometry(system.table)
    header["balls"] = [
        {
            "id": ball_id,
            "radius": float(ball.params.R),
            "ball_set": None if ball.ballset is None else ball.ballset.name,
        }
        for ball_id, ball in system.balls.items()
    ]
    return header


def _wait_for_unreal(
    background: BackgroundServer, process: subprocess.Popen[bytes], timeout: float
) -> Connection:
    """Wait for Unreal's ``hello``, giving up early when its process is gone"""

    async def poll() -> Connection | None:
        try:
            return await asyncio.wait_for(background.server.wait_for_client(), 0.2)
        except asyncio.TimeoutError:
            return None

    deadline = time.monotonic() + timeout
    while True:
        connection = background.run(poll())
        if connection is not None:
            return connection
        code = process.poll()
        if code is not None:
            raise RuntimeError(f"Unreal exited with code {code} before it connected")
        if time.monotonic() >= deadline:
            raise TimeoutError(f"Unreal did not connect within {timeout:g} s")


async def _collect(
    connection: Connection,
    request: dict[str, Any],
    trajectory: bytes,
    shape: tuple[int, int, int, int],
    part_timeout: float,
    process: subprocess.Popen[bytes],
) -> NDArray[np.uint8]:
    """Send ``render_frames`` and gather the image frames of the answer"""
    count, height, width, channels = shape
    stack = np.empty(shape, dtype=np.uint8)
    received = 0
    try:
        async for part in connection.request_parts(
            request, [trajectory], timeout=part_timeout
        ):
            if part.type != P.MsgType.FRAMES:
                raise ValueError(f"expected 'frames', got '{part.type}'")
            announced = P.require(part.data, "count", int)
            if announced != len(part.binaries):
                raise ValueError(
                    f"a 'frames' part announces {announced} images and carries "
                    f"{len(part.binaries)}"
                )
            for blob in part.binaries:
                index, pixels = decode_image(blob)
                if index != received:
                    raise ValueError(f"image {index} where image {received} was due")
                if received >= count:
                    raise ValueError(f"more than the {count} frames requested")
                if pixels.shape != (height, width, channels):
                    raise ValueError(
                        f"image {index} has shape {pixels.shape}, expected "
                        f"{(height, width, channels)}"
                    )
                stack[received] = pixels
                received += 1
    except asyncio.TimeoutError as exc:
        raise TimeoutError(
            f"Unreal sent nothing for {part_timeout:g} s after {received} of {count} "
            "frames"
        ) from exc
    except ConnectionClosed as exc:
        code = process.poll()
        raise RuntimeError(
            f"Unreal closed the connection after {received} of {count} frames"
            + ("" if code is None else f" (exit code {code})")
        ) from exc
    if received != count:
        raise ValueError(f"Unreal sent {received} frames, expected {count}")
    return stack


def _stop_process(process: subprocess.Popen[bytes], grace: float = 10.0) -> None:
    """Unreal quits on its own when the connection closes; kill it if it does not"""
    try:
        process.wait(timeout=grace)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()


__all__ = [
    "FORMATS",
    "IMAGE_FORMAT_VERSION",
    "IMAGE_HEADER",
    "IMAGE_MAGIC",
    "decode_image",
    "encode_image",
    "expected_frame_count",
    "export_frames",
    "install",
    "render",
    "write_images",
]
