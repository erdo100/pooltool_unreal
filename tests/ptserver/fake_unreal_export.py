"""A stand-in for Unreal in export mode, for the tests of ``ptserver.frames``.

Run it through ``POOLTOOL_UNREAL_EXE`` (a wrapper that starts it with the venv's
Python). It takes Unreal's command line (``-PtServer=ws://... -PtMode=export``),
connects, says ``hello``, and answers ``render_frames`` with synthetic image frames.

It implements the binary formats on its own (``struct``, no ``ptserver`` import), so
the tests also check ``ptserver.frames`` against an independent reader and writer.

Behaviour is set by environment variables:

``FAKE_UNREAL_LOG``
    Path of a JSON file; the fake writes ``argv`` and the ``render_frames`` request
    (without binaries) there, plus ``trajectory_t_end`` and ``trajectory_balls``.
``FAKE_UNREAL_PART``
    Frames per ``frames`` part (default 4).
``FAKE_UNREAL_BEHAVIOUR``
    ``normal`` (default); ``error`` (answers ``render_frames`` with ``error``);
    ``die`` (exits right after ``hello`` without answering); ``short`` (one frame too
    few); ``wrong_size`` (frames one pixel too narrow); ``wrong_index`` (second frame
    carries a wrong index); ``noexit`` is not needed, the fake quits when the
    connection closes.

Pixel ``(y, x, c)`` of frame ``i`` is :func:`pixel_value`; gray frames use ``c = 0``
only.
"""

from __future__ import annotations

import json
import math
import os
import struct
import sys

import numpy as np
from websockets.exceptions import ConnectionClosed
from websockets.sync.client import connect


def pixel_value(index: int, y: int, x: int, c: int, gray: bool) -> int:
    return (index * 7 + y * 3 + x * 5 + (0 if gray else c * 11)) % 256


def frame_pixels(index: int, width: int, height: int, gray: bool) -> np.ndarray:
    channels = 1 if gray else 3
    ys, xs, cs = np.meshgrid(
        np.arange(height), np.arange(width), np.arange(channels), indexing="ij"
    )
    return ((index * 7 + ys * 3 + xs * 5 + (0 if gray else cs * 11)) % 256).astype(
        np.uint8
    )


def encode_frame(pixels: np.ndarray, index: int) -> bytes:
    height, width, channels = pixels.shape
    return struct.pack("<4sHHIII", b"PTIM", 1, channels, width, height, index) + (
        pixels.tobytes()
    )


def trajectory_summary(blob: bytes) -> tuple[float, list[str]]:
    """``(t_end, ball ids)`` of a ``PTTR`` frame"""
    magic, version, count, _dt, _reserved = struct.unpack_from("<4sHHfI", blob, 0)
    assert magic == b"PTTR" and version == 1, (magic, version)
    entries = []
    for i in range(count):
        raw_id, samples, _flags = struct.unpack_from("<32sII", blob, 16 + 40 * i)
        entries.append((raw_id.rstrip(b"\0").decode(), samples))
    offset = 16 + 40 * count
    t_end = 0.0
    for _ball, samples in entries:
        data = np.frombuffer(blob, dtype="<f4", count=samples * 8, offset=offset)
        offset += samples * 32
        if samples:
            t_end = max(t_end, float(data.reshape(samples, 8)[-1, 0]))
    assert offset == len(blob), "trajectory frame has trailing bytes"
    return t_end, [ball for ball, _ in entries]


def send(ws, message: dict, binaries=()) -> None:
    if binaries:
        message = {**message, "binary_follows": len(binaries)}
    ws.send(json.dumps(message))
    for blob in binaries:
        ws.send(blob)


def receive(ws) -> tuple[dict, list[bytes]]:
    message = json.loads(ws.recv())
    blobs = [ws.recv() for _ in range(message.get("binary_follows", 0))]
    return message, blobs


def main(argv: list[str]) -> int:
    args = {a.split("=", 1)[0]: a.split("=", 1)[1] for a in argv if "=" in a}
    url, mode = args["-PtServer"], args["-PtMode"]
    behaviour = os.environ.get("FAKE_UNREAL_BEHAVIOUR", "normal")
    per_part = int(os.environ.get("FAKE_UNREAL_PART", "4"))
    log_path = os.environ.get("FAKE_UNREAL_LOG")
    log: dict = {"argv": argv}

    def flush() -> None:
        if log_path:
            with open(log_path, "w", encoding="utf-8") as fp:
                json.dump(log, fp)

    flush()
    with connect(url, compression=None, max_size=None) as ws:
        send(
            ws,
            {"type": "hello", "id": 1, "protocol": 1, "mode": mode, "client": "fake"},
        )
        welcome, _ = receive(ws)
        assert welcome["type"] == "welcome", welcome
        if behaviour == "die":
            return 3
        while True:
            message, blobs = receive(ws)
            if message["type"] == "ready":
                continue
            if message["type"] != "render_frames":
                send(
                    ws,
                    {
                        "type": "error",
                        "re": message.get("id"),
                        "code": "unknown_type",
                        "message": message["type"],
                    },
                )
                continue
            break
        t_end, balls = trajectory_summary(blobs[0])
        log.update(request=message, trajectory_t_end=t_end, trajectory_balls=balls)
        flush()
        if behaviour == "error":
            send(
                ws,
                {
                    "type": "error",
                    "re": message["id"],
                    "code": "internal",
                    "message": "fake failure",
                },
            )
        else:
            width, height = message["width"], message["height"]
            fps, gray = message["fps"], message["gray"]
            count = math.floor(t_end * fps + 1e-9) + 1
            if behaviour == "short":
                count -= 1
            sent = 0
            while sent < count or sent == 0:
                part = range(sent, min(sent + per_part, count))
                images = []
                for i in part:
                    index = 5 if behaviour == "wrong_index" and i == 1 else i
                    w = width - 1 if behaviour == "wrong_size" else width
                    images.append(encode_frame(frame_pixels(i, w, height, gray), index))
                sent += len(part)
                reply = {
                    "type": "frames",
                    "re": message["id"],
                    "count": len(part),
                    "more": sent < count,
                }
                send(ws, reply, images)
                if not part:
                    break
        # Quit when the server closes the connection, as Unreal does.
        try:
            while True:
                ws.recv()
        except ConnectionClosed:
            pass
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
