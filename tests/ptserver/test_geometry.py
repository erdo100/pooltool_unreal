"""Table geometry and camera conversion (package A5)"""

from __future__ import annotations

import json
import math

import numpy as np
import pytest

from pooltool.game.datatypes import GameType
from pooltool.objects.table.collection import TABLE_SPECS, TableName
from pooltool.objects.table.datatypes import Table
from pooltool.objects.table.specs import BilliardTableSpecs
from ptserver.geometry import camera_json, table_box, table_geometry

ALL_TABLES = list(TableName)


def _all_game_tables() -> list[tuple[str, Table]]:
    tables = [(f"game-{gt.name}", Table.from_game_type(gt)) for gt in GameType]
    tables += [(f"name-{name.name}", Table.prebuilt(name)) for name in TableName]
    return tables


@pytest.mark.parametrize(
    ("label", "table"), _all_game_tables(), ids=[t[0] for t in _all_game_tables()]
)
def test_geometry_matches_the_table_object(label: str, table: Table):
    geo = table_geometry(table)
    assert geo["table_type"] == str(table.table_type).upper()
    assert geo["w"] == pytest.approx(table.w, abs=1e-12)
    assert geo["l"] == pytest.approx(table.l, abs=1e-12)
    assert geo["height"] == table.height
    assert geo["lights_height"] == table.lights_height

    linear = {c["id"]: c for c in geo["cushions"]["linear"]}
    assert set(linear) == set(table.cushion_segments.linear)
    for cid, seg in table.cushion_segments.linear.items():
        assert linear[cid]["p1"] == [float(v) for v in seg.p1]
        assert linear[cid]["p2"] == [float(v) for v in seg.p2]
        assert linear[cid]["nose_radius"] == seg.nose_radius
    circular = {c["id"]: c for c in geo["cushions"]["circular"]}
    assert set(circular) == set(table.cushion_segments.circular)
    for cid, seg in table.cushion_segments.circular.items():
        assert circular[cid]["center"] == [float(v) for v in seg.center]
        assert circular[cid]["radius"] == seg.radius

    pockets = {p["id"]: p for p in geo["pockets"]}
    assert set(pockets) == set(table.pockets)
    for pid, pocket in table.pockets.items():
        assert pockets[pid]["center"] == [float(v) for v in pocket.center]
        assert pockets[pid]["radius"] == pocket.radius
        assert pockets[pid]["depth"] == pocket.depth

    # JSON-ready: plain Python types only
    assert json.loads(json.dumps(geo)) == geo


def test_every_game_type_has_a_table_kind():
    kinds = {gt: table_geometry(Table.from_game_type(gt)) for gt in GameType}
    assert kinds[GameType.EIGHTBALL]["model"] == "seven_foot_showood"
    assert kinds[GameType.NINEBALL]["model"] == "seven_foot_showood"
    assert kinds[GameType.SNOOKER]["model"] == "snooker_generic"
    for game_type in (GameType.THREECUSHION, GameType.SUMTOTHREE):
        geo = kinds[game_type]
        assert geo["table_type"] == "BILLIARD"
        assert geo["model"] is None
        assert geo["pockets"] == []
        assert geo["cushions"]["circular"] == []
        assert len(geo["cushions"]["linear"]) == 4


def test_pockets_only_on_pocket_and_snooker_tables():
    for name in TableName:
        geo = table_geometry(Table.prebuilt(name))
        if geo["table_type"] == "BILLIARD":
            assert geo["pockets"] == []
        else:
            assert len(geo["pockets"]) == 6


def test_box_encloses_the_playing_surface():
    for _, table in _all_game_tables():
        geo = table_geometry(table)
        box = geo["box"]
        assert box["x_min"] < 0 < geo["w"] < box["x_max"]
        assert box["y_min"] < 0 < geo["l"] < box["y_max"]
        assert box["top"] > 0
        assert box["floor"] == -geo["height"]


@pytest.mark.parametrize(
    "name", [TableName.SEVEN_FOOT_SHOWOOD, TableName.SNOOKER_GENERIC]
)
def test_box_equals_the_panda3d_measurement(name: TableName):
    """The glTF reader gives the numbers Panda3D's loader gives (no window needed)"""
    pytest.importorskip("panda3d")
    from pooltool.objects.table.render import TableRender

    table = Table.prebuilt(name)
    reference = TableRender(table).bounding_box()
    box = table_box(table)
    for field in ("x_min", "x_max", "y_min", "y_max", "top", "floor"):
        assert getattr(box, field) == pytest.approx(
            float(getattr(reference, field)), abs=1e-4
        ), field


def test_carom_box_has_rails():
    table = Table.prebuilt(TableName.BILLIARD_WIP)
    geo = table_geometry(table)
    carom = geo["carom"]
    margin = geo["cushion_width"] + carom["rail_width"]
    specs = TABLE_SPECS[TableName.BILLIARD_WIP]
    assert isinstance(specs, BilliardTableSpecs)
    assert geo["cushion_width"] == specs.cushion_width
    assert geo["box"]["x_min"] == pytest.approx(-margin)
    assert geo["box"]["x_max"] == pytest.approx(geo["w"] + margin)
    assert geo["box"]["top"] == carom["rail_top"] > geo["cushion_height"]
    profile = carom["cushion_profile"]
    assert profile[0] == [0.0, 0.0]
    assert max(z for _, z in profile) <= carom["rail_top"]
    assert max(d for d, _ in profile) == pytest.approx(geo["cushion_width"])


def test_model_tables_have_no_carom_block():
    for name in (TableName.SEVEN_FOOT_SHOWOOD, TableName.SNOOKER_GENERIC):
        assert "carom" not in table_geometry(Table.prebuilt(name))


def test_cushion_width_agrees_with_the_jaw_segments():
    """For pocket tables the side jaw segments start ``cushion_width`` outside"""
    for name in (TableName.SEVEN_FOOT_SHOWOOD, TableName.SNOOKER_GENERIC):
        table = Table.prebuilt(name)
        geo = table_geometry(table)
        seg5 = table.cushion_segments.linear["5"]
        assert geo["cushion_width"] == pytest.approx(-float(seg5.p1[0]))


def test_diamonds():
    geo = table_geometry(Table.prebuilt(TableName.BILLIARD_WIP))
    d = geo["diamonds"]
    assert len(d["long"]) == 7
    assert len(d["short"]) == 3
    assert d["long"][3] == pytest.approx(geo["l"] / 2)
    assert d["short"][1] == pytest.approx(geo["w"] / 2)
    assert d["offset"] > geo["cushion_width"]


def test_camera_none():
    assert camera_json(None) is None


def _panda_world(state):
    """Camera world position and axes through Panda3D's own node hierarchy"""
    from panda3d.core import NodePath

    root = NodePath("render")
    fixation = root.attachNewNode("fixation")
    cam = fixation.attachNewNode("camera")
    cam.setPos(*state.cam_pos)
    cam.setHpr(*state.cam_hpr)
    if state.fixation_pos is not None:
        fixation.setPos(*state.fixation_pos)
        fixation.setHpr(*state.fixation_hpr)
    pos = cam.getPos(root)
    quat = cam.getQuat(root)
    return (
        np.array(pos),
        np.array(quat.getForward()),
        np.array(quat.getUp()),
    )


def test_camera_states_match_panda3d_composition():
    pytest.importorskip("panda3d")
    from pooltool.ani.camera import CameraState
    from pooltool.ani.camera.states import camera_states

    states = dict(camera_states)
    shipped = set(states)
    assert states, "pooltool ships camera states"
    # A few oblique, rolled, un-fixated states on top of the shipped ones
    states["oblique"] = CameraState(
        cam_hpr=(90.0, 12.0, 7.0),
        cam_pos=(1.7, 0.2, 0.1),
        fixation_hpr=(33.0, 5.0, -41.0),
        fixation_pos=(0.4, 1.2, 0.03),
    )
    states["loose"] = CameraState(
        cam_hpr=(200.0, -35.0, 10.0),
        cam_pos=(0.5, -2.0, 1.4),
        fixation_hpr=None,
        fixation_pos=None,
    )
    for name, state in states.items():
        cam = camera_json(state)
        assert cam is not None
        if state.fixation_pos is None:
            # un-fixated: the node sits in world space (fixation node at identity)
            pos, forward, up = _panda_world(
                CameraState(state.cam_hpr, state.cam_pos, None, None)
            )
        else:
            pos, forward, up = _panda_world(state)
        assert np.allclose(cam["position"], pos, atol=1e-4), name
        assert np.allclose(cam["up"], up, atol=1e-4), name
        direction = np.array(cam["look_at"]) - np.array(cam["position"])
        direction /= np.linalg.norm(direction)
        assert np.allclose(direction, forward, atol=1e-4), name
        if name in shipped:
            # pooltool's camera looks at its fixation point
            assert state.fixation_pos is not None
            assert np.allclose(cam["look_at"], state.fixation_pos, atol=1e-3), name


def test_camera_fov_is_horizontal_for_the_aspect_ratio():
    from pooltool.ani.camera import CameraState

    state = CameraState((90.0, 0.0, 0.0), (2.0, 0.0, 0.0), (0.0, 0.0, 0.0), (0, 0, 0))
    wide = camera_json(state, aspect_ratio=1.6)
    assert wide is not None
    assert wide["fov"] == pytest.approx(
        math.degrees(2 * math.atan(math.tan(math.radians(15)) * 1.6))
    )
    square = camera_json(state, aspect_ratio=1.0)
    assert square is not None
    assert square["fov"] == pytest.approx(30.0)
    assert json.loads(json.dumps(wide)) == wide
