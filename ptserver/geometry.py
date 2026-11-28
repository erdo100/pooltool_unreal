"""Table geometry for Unreal, and camera states in protocol form.

Owner: package A5. ``welcome`` and ``state`` carry :func:`table_geometry`; Unreal
builds the carom table procedurally from it and checks the pocket positions of the
pool and snooker models against it. The object's fields are fixed in
``ue_port/CONTRACT.md`` ("TableGeometry"); the optional fields added here are listed
in the report ``plan/wave-a/A5.md`` and in :func:`table_geometry`.

Nothing in this module needs Panda3D. The outer extent of a table model (``box``) is
read from the model's glTF file directly, and gives the same numbers as
``TableRender.bounding_box`` (a test compares them when Panda3D is installed).
"""

from __future__ import annotations

import json
import math
import struct
from functools import cache
from pathlib import Path
from typing import Any

import numpy as np
from numpy.typing import NDArray

from pooltool.ani.constants import model_dir
from pooltool.ani.table_box import TableBox
from pooltool.objects.table.collection import TABLE_SPECS
from pooltool.objects.table.datatypes import Table
from pooltool.objects.table.specs import (
    BilliardTableSpecs,
    PocketTableSpecs,
    SnookerTableSpecs,
    TableType,
)

# Design numbers for the procedurally built carom table. pooltool has no model for it;
# these are plain choices, a regulation table's frame is about this size.
RAIL_WIDTH = 0.10
"""Wooden rail outside the cushion (m)"""
RAIL_TOP_ABOVE_NOSE = 0.008
"""How far the rail top stands above the cushion nose (m)"""
SLATE_THICKNESS = 0.045
"""Slate below the cloth (m)"""
APRON_DEPTH = 0.12
"""How far the rails reach down below the cloth (m)"""
LEG_SIZE = 0.12
"""Square leg, side length (m)"""
LEG_INSET = 0.08
"""Leg centre line from the rail's outer edge, inwards (m)"""
DIAMOND_RADIUS = 0.006
"""Radius of a diamond sight on the rail top (m)"""
CLOTH_COLOR = (0.07, 0.30, 0.55)
RAIL_COLOR = (0.28, 0.16, 0.08)
DIAMOND_COLOR = (0.93, 0.90, 0.80)

LONG_DIVISIONS = 8
"""A long side has 8 divisions, so 7 diamonds; a short side has 4, so 3 diamonds"""
SHORT_DIVISIONS = 4

DEFAULT_ASPECT_RATIO = 1.6
"""pooltool's window aspect ratio (``SystemConfig.aspect_ratio``)"""
VERTICAL_FOV = 30.0
"""Panda3D's default lens, which pooltool's main camera uses unchanged (degrees)"""


def table_geometry(table: Table) -> dict[str, Any]:
    """The table as a protocol ``TableGeometry`` object (metres, pooltool axes)

    The fields of ``ue_port/CONTRACT.md`` are always present. Optional fields:

    - ``cushion_width``: distance from the playing surface edge to the rail (m).
    - ``cushion_height``: height of the cushion nose above the cloth (m).
    - ``diamonds``: ``{"long": [y, ...], "short": [x, ...], "offset": m}``. The
      sights sit on the rail top, ``offset`` outside the cushion line (the sights of
      the left rail are at ``x = -offset``, of the right rail at ``x = w + offset``,
      likewise for ``y``).
    - ``carom``: only when ``model`` is ``null``; what Unreal needs to build the
      table: ``cushion_profile`` (polyline of ``[distance outwards, height]`` for one
      cushion, ``(0, 0)`` is the playing surface edge at the cloth), ``rail_width``,
      ``rail_top``, ``slate_thickness``, ``apron_depth``, ``leg_size``, ``leg_inset``,
      ``diamond_radius`` and the colours ``cloth``, ``rail``, ``diamond`` (RGB, 0 to
      1).
    """
    linear = [
        {
            "id": seg.id,
            "p1": _vec(seg.p1),
            "p2": _vec(seg.p2),
            "nose_radius": float(seg.nose_radius),
        }
        for seg in table.cushion_segments.linear.values()
    ]
    circular = [
        {"id": seg.id, "center": _vec(seg.center), "radius": float(seg.radius)}
        for seg in table.cushion_segments.circular.values()
    ]
    pockets = [
        {
            "id": pocket.id,
            "center": _vec(pocket.center),
            "radius": float(pocket.radius),
            "depth": float(pocket.depth),
        }
        for pocket in table.pockets.values()
    ]
    box = table_box(table)
    cushion_width = _cushion_width(table)
    cushion_height = _cushion_height(table)
    model = _model_name(table)
    geometry: dict[str, Any] = {
        "table_type": str(table.table_type).upper(),
        "model": model,
        "w": float(table.w),
        "l": float(table.l),
        "height": float(table.height),
        "lights_height": float(table.lights_height),
        "box": {
            "x_min": float(box.x_min),
            "x_max": float(box.x_max),
            "y_min": float(box.y_min),
            "y_max": float(box.y_max),
            "top": float(box.top),
            "floor": float(box.floor),
        },
        "cushions": {"linear": linear, "circular": circular},
        "pockets": pockets,
        "cushion_width": cushion_width,
        "cushion_height": cushion_height,
        "diamonds": _diamonds(table, cushion_width + _rail_width(table) / 2),
    }
    if model is None:
        nose = _nose_radius(table)
        geometry["carom"] = {
            "cushion_profile": _cushion_profile(cushion_width, cushion_height, nose),
            "rail_width": RAIL_WIDTH,
            "rail_top": cushion_height + RAIL_TOP_ABOVE_NOSE,
            "slate_thickness": SLATE_THICKNESS,
            "apron_depth": APRON_DEPTH,
            "leg_size": LEG_SIZE,
            "leg_inset": LEG_INSET,
            "diamond_radius": DIAMOND_RADIUS,
            "cloth": list(CLOTH_COLOR),
            "rail": list(RAIL_COLOR),
            "diamond": list(DIAMOND_COLOR),
        }
    return geometry


def table_box(table: Table) -> TableBox:
    """The table's outer extent, without Panda3D

    For a table with a model this is the model's bounding box, as Panda3D measures it
    (``TableRender.bounding_box``). pooltool draws the carom tables as the bare
    playing surface; here they get the rails of the procedural table of
    :func:`table_geometry`, so a ball that leaves the table lands on a rail, as it will
    look in Unreal.
    """
    model = _model_name(table)
    floor = -float(table.height)
    if model is not None:
        low, high = _glb_bounds(model)
        return TableBox(
            w=table.w,
            l=table.l,
            x_min=float(low[0]),
            x_max=float(high[0]),
            y_min=float(low[1]),
            y_max=float(high[1]),
            top=float(high[2]),
            floor=floor,
        )
    margin = _cushion_width(table) + _rail_width(table)
    return TableBox(
        w=table.w,
        l=table.l,
        x_min=-margin,
        x_max=table.w + margin,
        y_min=-margin,
        y_max=table.l + margin,
        top=_cushion_height(table) + RAIL_TOP_ABOVE_NOSE,
        floor=floor,
    )


def camera_json(
    camera_state: Any, aspect_ratio: float = DEFAULT_ASPECT_RATIO
) -> dict[str, Any] | None:
    """A pooltool ``CameraState`` as a protocol ``Camera`` object, ``None`` for none

    pooltool's camera node is a child of the fixation node when the camera is
    fixated, and the state holds the positions and Panda3D HPR angles of both. They are
    composed here to a world position. ``look_at`` is on the view axis at the distance of
    the fixation point when there is one (pooltool's camera always looks at it, so it is
    the fixation point), else the point where the view ray meets the
    cloth, or a point 1 m ahead when it does not. ``up`` (optional) is the camera's up
    direction; it matters for a view straight down, where it says which way the image
    is turned. ``fov`` is the horizontal field of view for ``aspect_ratio``: pooltool
    keeps Panda3D's 30 degree vertical field of view.
    """
    if camera_state is None:
        return None
    cam_rot = _hpr_matrix(camera_state.cam_hpr)
    cam_pos = np.asarray(camera_state.cam_pos, dtype=np.float64)
    if camera_state.fixation_pos is None:
        position, rotation = cam_pos, cam_rot
        fixation = None
    else:
        fixation = np.asarray(camera_state.fixation_pos, dtype=np.float64)
        fix_rot = _hpr_matrix(
            camera_state.fixation_hpr
            if camera_state.fixation_hpr is not None
            else (0.0, 0.0, 0.0)
        )
        position = fixation + fix_rot @ cam_pos
        rotation = fix_rot @ cam_rot
    forward = rotation @ np.array([0.0, 1.0, 0.0])
    up = rotation @ np.array([0.0, 0.0, 1.0])
    if fixation is not None:
        look_at = position + forward * float(np.linalg.norm(fixation - position))
    elif forward[2] < -1e-9 and position[2] > 0:
        look_at = position + forward * (position[2] / -forward[2])
    else:
        look_at = position + forward
    hfov = math.degrees(
        2 * math.atan(math.tan(math.radians(VERTICAL_FOV) / 2) * aspect_ratio)
    )
    return {
        "position": _vec(position),
        "look_at": _vec(look_at),
        "up": _vec(up),
        "fov": float(hfov),
    }


def _hpr_matrix(hpr: Any) -> NDArray[np.float64]:
    """Rotation matrix (column vectors) of Panda3D heading, pitch, roll in degrees

    Panda3D is right-handed with +z up and +y forward: heading turns about +z, pitch
    about +x, roll about +y; the rotation applies roll first, then pitch, then heading.
    """
    h, p, r = (math.radians(float(a)) for a in hpr)
    ch, sh = math.cos(h), math.sin(h)
    cp, sp = math.cos(p), math.sin(p)
    cr, sr = math.cos(r), math.sin(r)
    rz = np.array([[ch, -sh, 0.0], [sh, ch, 0.0], [0.0, 0.0, 1.0]])
    rx = np.array([[1.0, 0.0, 0.0], [0.0, cp, -sp], [0.0, sp, cp]])
    ry = np.array([[cr, 0.0, sr], [0.0, 1.0, 0.0], [-sr, 0.0, cr]])
    return rz @ rx @ ry


def _model_name(table: Table) -> str | None:
    """The model folder, ``None`` for the null model (the carom tables)"""
    descr = table.model_descr
    if descr is None or descr.name == "null":
        return None
    return descr.name


def _specs_for(
    table: Table,
) -> PocketTableSpecs | SnookerTableSpecs | BilliardTableSpecs:
    """The prebuilt specs behind a table, or the type's defaults for a custom one

    ``Table`` does not keep the cushion width and nose radius it was built from.
    """
    for specs in TABLE_SPECS.values():
        if (
            specs.table_type == table.table_type
            and specs.model_descr == table.model_descr
            and math.isclose(specs.l, table.l, abs_tol=1e-9)  # type: ignore[attr-defined]
            and math.isclose(specs.w, table.w, abs_tol=1e-9)  # type: ignore[attr-defined]
        ):
            return specs  # type: ignore[return-value]
    if table.table_type == TableType.POCKET:
        return PocketTableSpecs()
    if table.table_type == TableType.SNOOKER:
        return SnookerTableSpecs()
    return BilliardTableSpecs()


def _cushion_width(table: Table) -> float:
    return float(_specs_for(table).cushion_width)


def _nose_radius(table: Table) -> float:
    return float(_specs_for(table).cushion_nose_radius)


def _rail_width(table: Table) -> float:
    """Rail outside the cushion: the procedural table's, else what the model shows"""
    model = _model_name(table)
    if model is None:
        return RAIL_WIDTH
    low, high = _glb_bounds(model)
    return float(max(-low[0], high[0] - table.w, -low[1], high[1] - table.l)) - (
        _cushion_width(table)
    )


def _cushion_height(table: Table) -> float:
    heights = [float(seg.p1[2]) for seg in table.cushion_segments.linear.values()]
    return max(heights, default=0.0)


def _cushion_profile(
    cushion_width: float, cushion_height: float, nose_radius: float
) -> list[list[float]]:
    """One cushion's cross-section: ``[distance outwards, height]``, cloth upwards

    The face is vertical up to the nose, then the rubber's top runs outwards to the
    rail. Contact points of balls are on the face, at the nose height.
    """
    return [
        [0.0, 0.0],
        [0.0, cushion_height - nose_radius],
        [nose_radius, cushion_height],
        [cushion_width, cushion_height + RAIL_TOP_ABOVE_NOSE / 2],
        [cushion_width, 0.0],
    ]


def _diamonds(table: Table, offset: float) -> dict[str, Any]:
    long_side = [table.l * i / LONG_DIVISIONS for i in range(1, LONG_DIVISIONS)]
    short_side = [table.w * i / SHORT_DIVISIONS for i in range(1, SHORT_DIVISIONS)]
    return {"long": long_side, "short": short_side, "offset": float(offset)}


@cache
def _glb_bounds(model: str) -> tuple[NDArray[np.float64], NDArray[np.float64]]:
    """Axis-aligned bounds of a table model in pooltool's axes (z up)

    Reads the mesh vertices of ``pooltool/models/table/<model>/<model>.glb``, applies
    the node transforms, and converts glTF's y-up axes to Panda3D's z-up ones as
    Panda3D's loader does: ``(x, y, z) -> (x, -z, y)``.
    """
    return _gltf_bounds(model_dir / "table" / model / f"{model}.glb")


def _gltf_bounds(path: Path) -> tuple[NDArray[np.float64], NDArray[np.float64]]:
    data = path.read_bytes()
    magic, _, _ = struct.unpack_from("<III", data, 0)
    if magic != 0x46546C67:
        raise ValueError(f"{path} is not a binary glTF file")
    document: dict[str, Any] = {}
    binary = b""
    offset = 12
    while offset < len(data):
        length, kind = struct.unpack_from("<II", data, offset)
        chunk = data[offset + 8 : offset + 8 + length]
        if kind == 0x4E4F534A:  # "JSON"
            document = json.loads(chunk)
        elif kind == 0x004E4942:  # "BIN\0"
            binary = chunk
        offset += 8 + length

    nodes = document["nodes"]
    lows: list[NDArray[np.float64]] = []
    highs: list[NDArray[np.float64]] = []

    def visit(index: int, parent: NDArray[np.float64]) -> None:
        node = nodes[index]
        world = parent @ _node_matrix(node)
        if "mesh" in node:
            for primitive in document["meshes"][node["mesh"]]["primitives"]:
                points = _read_positions(document, binary, primitive["attributes"])
                homogeneous = np.c_[points, np.ones(len(points))]
                moved = (homogeneous @ world.T)[:, :3]
                lows.append(moved.min(axis=0))
                highs.append(moved.max(axis=0))
        for child in node.get("children", []):
            visit(child, world)

    scene = document["scenes"][document.get("scene", 0)]
    for index in scene["nodes"]:
        visit(index, np.eye(4))

    low = np.min(lows, axis=0)
    high = np.max(highs, axis=0)
    # y-up to z-up: (x, y, z) -> (x, -z, y)
    return (
        np.array([low[0], -high[2], low[1]]),
        np.array([high[0], -low[2], high[1]]),
    )


def _node_matrix(node: dict[str, Any]) -> NDArray[np.float64]:
    if "matrix" in node:
        return np.array(node["matrix"], dtype=np.float64).reshape(4, 4).T
    x, y, z, w = node.get("rotation", (0.0, 0.0, 0.0, 1.0))
    rotation = np.array(
        [
            [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
        ]
    )
    scale = np.array(node.get("scale", (1.0, 1.0, 1.0)), dtype=np.float64)
    matrix = np.eye(4)
    matrix[:3, :3] = rotation * scale
    matrix[:3, 3] = node.get("translation", (0.0, 0.0, 0.0))
    return matrix


def _read_positions(
    document: dict[str, Any], binary: bytes, attributes: dict[str, int]
) -> NDArray[np.float64]:
    accessor = document["accessors"][attributes["POSITION"]]
    view = document["bufferViews"][accessor["bufferView"]]
    count = accessor["count"]
    stride = view.get("byteStride", 12)
    start = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
    raw = np.frombuffer(binary, dtype=np.uint8, count=stride * count, offset=start)
    floats = raw.reshape(count, stride)[:, :12].copy().view("<f4")
    return floats.reshape(count, 3).astype(np.float64)


def _vec(v: Any) -> list[float]:
    return [float(x) for x in v]


__all__ = ["camera_json", "table_box", "table_geometry"]
