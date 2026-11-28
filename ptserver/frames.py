"""Frame export: Unreal renders a shot offscreen, Python stores the images.

Owner: package A8. :func:`render` is the Unreal counterpart of
``pooltool.ani.image.image_stack``; the images go through pooltool's existing writers
(``pooltool.ani.image.io``).

Binary image frame (``ue_port/CONTRACT.md``, "Binary image frame"), little-endian::

    header  20 bytes   magic "PTIM", uint16 version (1), uint16 channels (1 or 3),
                       uint32 width, uint32 height, uint32 frame index
    pixels  height x width x channels uint8, top row first, RGB order

Skeleton status (A0): the image frame codec works; :func:`render` is a stub.
"""

from __future__ import annotations

import struct
from typing import Any

import numpy as np
from numpy.typing import NDArray

from ptserver.server import Server

IMAGE_MAGIC = b"PTIM"
IMAGE_FORMAT_VERSION = 1
IMAGE_HEADER = struct.Struct("<4sHHIII")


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


def render(
    system: Any,
    size: tuple[int, int] = (230, 144),
    fps: float = 30.0,
    camera_state: Any = None,
    gray: bool = False,
) -> NDArray[np.uint8]:
    """Render a shot in Unreal; same arguments and result as ``image_stack``"""
    raise NotImplementedError("frame export is package A8's to write")


def install(server: Server) -> None:
    """Export mode needs no handlers for Unreal's requests so far"""


__all__ = [
    "IMAGE_FORMAT_VERSION",
    "IMAGE_HEADER",
    "IMAGE_MAGIC",
    "decode_image",
    "encode_image",
    "install",
    "render",
]
