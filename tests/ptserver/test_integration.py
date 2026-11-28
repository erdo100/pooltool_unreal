"""Where the wave A packages meet (owner: the integrator)

Each package tests its own part; these tests pin the seams between them: the server
modules stay free of Panda3D now that pooltool is (A1 with A2 to A8), every handler
module plugs into every mode the way the contract says (A2, A6, A7, A8), the table
geometry the server sends is plain JSON as the contract has it (A2, A5), and playback
in Python follows the same rule as the C++ core (A3, A4).
"""

from __future__ import annotations

import json
import subprocess
import sys
from importlib import import_module
from pathlib import Path

import numpy as np
import pytest

from pooltool.objects.table.collection import TABLE_SPECS, TableName
from pooltool.objects.table.datatypes import Table
from ptserver import geometry
from ptserver import protocol as P
from ptserver.server import INSTALLERS, Server
from ptserver.trajectory import BallFlag, sample_track

REPO = Path(__file__).resolve().parents[2]

PTSERVER_MODULES = (
    "ptserver",
    "ptserver.__main__",
    "ptserver.protocol",
    "ptserver.server",
    "ptserver.trajectory",
    "ptserver.geometry",
    "ptserver.game",
    "ptserver.session",
    "ptserver.launch",
    "ptserver.viewer",
    "ptserver.frames",
)

NO_PANDA3D = """
import importlib, json, sys
for name in json.loads(sys.argv[1]):
    importlib.import_module(name)
loaded = sorted(m for m in sys.modules if m.split(".")[0] in ("panda3d", "direct"))
print(json.dumps(loaded))
"""

GAME_MESSAGES = {
    P.MsgType.NEW_GAME,
    P.MsgType.PLACE_CUE_BALL,
    P.MsgType.CALL_SHOT,
    P.MsgType.SHOOT,
    P.MsgType.REPLAY,
}


def test_every_server_module_imports_without_panda3d():
    """The server runs where Panda3D is not installed, and starts faster"""
    result = subprocess.run(
        [sys.executable, "-c", NO_PANDA3D, json.dumps(PTSERVER_MODULES)],
        check=True,
        cwd=REPO,
        capture_output=True,
        text=True,
        timeout=120,
    )
    assert json.loads(result.stdout.strip().splitlines()[-1]) == []


def test_every_installer_exists_and_plugs_into_every_mode():
    for name in INSTALLERS:
        assert callable(import_module(name).install), name
    for mode in sorted(P.MODES):
        server = Server(mode)
        handled = set(server.handlers)
        if mode == P.Mode.GAME:
            assert GAME_MESSAGES <= handled
        else:
            # Viewer and export servers are asked nothing but hello by Unreal
            assert not (GAME_MESSAGES & handled), mode


@pytest.mark.parametrize("name", [member.name for member in TableName])
def test_table_geometry_is_plain_json_with_model_null_for_carom(name: str):
    table = Table.from_table_specs(TABLE_SPECS[TableName[name]])
    data = geometry.table_geometry(table)
    assert json.loads(P.encode({"type": "x", "table": data}))["table"] == data
    if data["table_type"] == "BILLIARD" or not data["pockets"]:
        assert data["model"] is None
        assert "carom" in data
    else:
        assert isinstance(data["model"], str) and data["model"] != "null"
    box = geometry.table_box(table)
    assert data["box"]["x_min"] <= 0 and data["box"]["x_max"] >= data["w"]
    assert data["box"]["y_min"] <= 0 and data["box"]["y_max"] >= data["l"]
    assert box.x_min <= 0 and box.x_max >= table.w


def test_playback_at_the_last_time_takes_the_last_sample_as_the_cpp_core_does():
    """A3's sample_track (the reference for the fixtures) and A4's Sampling.cpp agree
    on equal neighbouring times at the end: the later sample applies, and a flagged ball
    is hidden only after it"""
    identity = [1.0, 0.0, 0.0, 0.0]
    samples = np.array(
        [
            [0.0, 0.1, 0.1, 0.03, *identity],
            [0.5, 0.2, 0.1, 0.03, *identity],
            [0.5, 0.2, 0.1, -0.05, *identity],
        ],
        dtype=np.float32,
    )
    pos, _, visible = sample_track(samples, 0.5, BallFlag.POCKETED)
    assert visible and pos[2] == pytest.approx(-0.05)
    _, _, visible = sample_track(samples, 0.5001, BallFlag.POCKETED)
    assert not visible
    _, _, visible = sample_track(samples, 0.5001, 0)
    assert visible
