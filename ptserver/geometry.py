"""Table geometry for Unreal, and camera states in protocol form.

Owner: package A5. ``welcome`` and ``state`` carry :func:`table_geometry`; Unreal
builds the carom table procedurally from it and checks the pocket positions of the
pool and snooker models against it. The object's fields are fixed in
``ue_port/CONTRACT.md`` ("TableGeometry").

Skeleton status (A0): :func:`table_geometry` gives the contract's required fields;
:func:`table_box` estimates the outer extent from the cushion width (the model-based
box needs Panda3D); :func:`camera_json` handles only ``None``.
"""

from __future__ import annotations

from typing import Any

from pooltool.ani.table_box import TableBox
from pooltool.objects.table.datatypes import Table


def table_geometry(table: Table) -> dict[str, Any]:
    """The table as a protocol ``TableGeometry`` object (metres, pooltool axes)"""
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
    return {
        "table_type": str(table.table_type).upper(),
        "model": table.model_descr.name if table.model_descr is not None else None,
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
    }


def table_box(table: Table) -> TableBox:
    """The table's outer extent without Panda3D (skeleton: an estimate)"""
    heights = [float(seg.height) for seg in table.cushion_segments.linear.values()]
    top = max(heights, default=0.0)
    margin = 0.1
    return TableBox(
        w=table.w,
        l=table.l,
        x_min=-margin,
        x_max=table.w + margin,
        y_min=-margin,
        y_max=table.l + margin,
        top=top,
        floor=-table.height,
    )


def camera_json(camera_state: Any) -> dict[str, Any] | None:
    """A pooltool ``CameraState`` as a protocol ``Camera`` object, ``None`` for none"""
    if camera_state is None:
        return None
    raise NotImplementedError("camera_json is package A5's to write")


def _vec(v: Any) -> list[float]:
    return [float(x) for x in v]


__all__ = ["camera_json", "table_box", "table_geometry"]
