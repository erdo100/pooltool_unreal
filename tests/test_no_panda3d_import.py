"""``import pooltool`` and what a game server needs from it work without Panda3D.

The interactive interface (``pt.show``, ``pt.Game``, ``run-pooltool``) needs Panda3D and
loads it on first use. Each check runs in a fresh interpreter, because this test session
may already have imported Panda3D for other tests.
"""

from __future__ import annotations

import subprocess
import sys
import textwrap
from pathlib import Path

import pooltool

# The children run from the directory holding the pooltool under test, so that they
# import the same pooltool as this process.
ROOT = Path(pooltool.__file__).resolve().parent.parent


def _run(code: str, *args: str) -> str:
    result = subprocess.run(
        [sys.executable, "-c", textwrap.dedent(code), *args],
        check=False,
        cwd=ROOT,
        capture_output=True,
        text=True,
        timeout=600,
    )
    assert result.returncode == 0, result.stderr
    return result.stdout


GAME_SERVER = """
import sys
import tempfile
from pathlib import Path

import numpy as np

import pooltool as pt
import pooltool.ai
import pooltool.ani.image.io as image_io
import pooltool.ani.off_table as off_table
import pooltool.ruleset
import pooltool.serialize
from pooltool.ani.table_box import TableBox
from pooltool.evolution.continuous import continuize_ball
from pooltool.evolution.engine import SimulationEngine
from pooltool.physics.resolve.resolver import default_resolver_3d


def panda_modules():
    return sorted(m for m in sys.modules if m.split(".")[0] in ("panda3d", "direct"))


tmp = Path(tempfile.mkdtemp())

# One shot per game type, simulated, continuized and judged by its ruleset.
for game_type in pt.GameType:
    pt.get_ruleset(game_type, enforce_rules=False)()
    ruleset = pt.get_ruleset(game_type)(players=[pt.Player("A"), pt.Player("B")])

    table = pt.Table.from_game_type(game_type)
    balls = pt.get_rack(game_type, table)
    cue = pt.Cue.from_game_type(game_type)
    cue.cue_ball_id = ruleset.shot_constraints.cueball(balls)
    system = pt.System(table=table, balls=balls, cue=cue)

    target = next(ball_id for ball_id in balls if ball_id != cue.cue_ball_id)
    system.strike(V0=2.0, phi=pt.aim.at_ball(system, target))
    pt.simulate(system, inplace=True)
    pt.continuize(system, inplace=True)
    assert system.simulated and system.continuized, game_type

    ruleset.process_and_advance(system)

    path = tmp / "shot.msgpack"
    system.save(path)
    loaded = pt.System.load(path)
    for ball_id, ball in system.balls.items():
        assert loaded.balls[ball_id].history == ball.history, game_type

# A ball flying off the table gets its tail, as the trajectories sent to a front end do.
table = pt.Table.default()
ball = pt.Ball.create("cue")
ball.state.rvw[0] = [0.2, table.l / 4, ball.params.R + 0.05]
ball.state.rvw[1] = [-2.0, 0.0, 1.0]
ball.state.s = pt.constants.airborne
shot = pt.System(cue=pt.Cue(cue_ball_id="cue"), table=table, balls=(ball,))
engine = SimulationEngine(is_3d=True, resolver=default_resolver_3d())
pt.simulate(shot, engine=engine, inplace=True)
crossing = off_table.crossing_event(shot, "cue")
assert crossing is not None
box = TableBox(table.w, table.l, -0.15, table.w + 0.15, -0.15, table.l + 0.15, 0.047, -0.708)
history = off_table.with_tail(
    continuize_ball(shot.balls["cue"], 0.01),
    off_table.exit_state(crossing),
    ball.params,
    box,
    0.01,
)
assert len(history.ts) > 0

# The image formats write and read frames.
frames = np.random.default_rng(0).integers(0, 256, (2, 4, 6, 3), dtype=np.uint8)
for storage, name in [
    (image_io.NpyImages, "frames.npy"),
    (image_io.HDF5Images, "frames.h5"),
    (image_io.GzipArrayImages, "frames.gz"),
]:
    storage(tmp / name).save(frames)
    assert np.array_equal(storage.read(tmp / name).ravel(), frames.ravel()), name
image_io.ImageZip(tmp / "frames.zip", ext="png").save(frames)
assert np.array_equal(image_io.ImageZip.read(tmp / "frames.zip"), frames)

assert not panda_modules(), panda_modules()

# The interface names are still there and resolve, which loads Panda3D.
assert {"show", "Game", "interact"} <= set(dir(pt))
from pooltool import Game, show

assert callable(pt.show) and pt.show is show
assert isinstance(pt.Game, type) and pt.Game is Game
assert pt.interact.show is show
assert callable(pt.image.save_images) and callable(pt.image.image_stack)
assert isinstance(pt.system.SystemRender, type)
assert panda_modules()

import pooltool.ani.constants
import pooltool.resources

assert pooltool.ani.constants.model_dir == pooltool.resources.model_dir
assert pooltool.ani.constants.model_dir.is_dir()
print("ok")
"""


def test_game_server_runs_without_panda3d():
    assert _run(GAME_SERVER).strip().endswith("ok")


# The modules of pooltool.ani that need no Panda3D. Every other module there, every
# render module, pooltool.interact and pooltool.main belong to the interface.
PANDA3D_FREE_IN_ANI = [
    "pooltool.ani",
    "pooltool.ani.image",
    "pooltool.ani.image.io",
    "pooltool.ani.image.utils",
    "pooltool.ani.off_table",
    "pooltool.ani.table_box",
]

EVERY_MODULE_OUTSIDE_THE_INTERFACE = """
import importlib
import sys
from pathlib import Path

import pooltool

panda3d_free_in_ani = set(sys.argv[1:])

root = Path(pooltool.__file__).parent
names = []
for path in sorted(root.rglob("*.py")):
    parts = path.relative_to(root.parent).with_suffix("").parts
    if parts[-1] == "__init__":
        parts = parts[:-1]
    if not parts[-1].startswith("test_"):
        names.append(".".join(parts))

missing = panda3d_free_in_ani - set(names)
assert not missing, f"no such modules: {sorted(missing)}"


def is_interface(name):
    if name.startswith("pooltool.ani.") and name not in panda3d_free_in_ani:
        return True
    return name.endswith(".render") or name in ("pooltool.interact", "pooltool.main")


for name in names:
    if is_interface(name):
        continue
    importlib.import_module(name)
    loaded = [m for m in sys.modules if m.split(".")[0] in ("panda3d", "direct")]
    assert not loaded, f"importing {name} loads Panda3D"
print("ok")
"""


def test_every_module_outside_the_interface_imports_without_panda3d():
    """Enumerates pooltool's modules, so a new one that loads Panda3D is caught"""
    out = _run(EVERY_MODULE_OUTSIDE_THE_INTERFACE, *PANDA3D_FREE_IN_ANI)
    assert out.strip().endswith("ok")


INTERFACE_SETTINGS = """
import sys

import pooltool

assert "panda3d.core" not in sys.modules

# interact.py loads the Panda3D interface only when it is used (pt.show, Game,
# ShotViewer), and the settings must be in place by then
import pooltool.interact

assert "panda3d.core" not in sys.modules
from pooltool.interact import ShotViewer  # noqa: F401
from panda3d.core import ConfigVariableBool, ConfigVariableInt

from pooltool.config import settings

win_size = ConfigVariableInt("win-size")
gl_version = ConfigVariableInt("gl-version")
applied = (
    win_size.get_word(0),
    win_size.get_word(1),
    ConfigVariableBool("show-frame-rate-meter").get_value(),
    ConfigVariableBool("sync-video").get_value(),
    ConfigVariableBool("gl-check-errors").get_value(),
    ConfigVariableBool("fullscreen").get_value(),
    gl_version.get_word(0),
    gl_version.get_word(1),
)
expected = (
    settings.system.window_width,
    settings.system.window_height,
    settings.system.show_frame_rate,
    settings.system.sync_video,
    settings.system.gl_check_errors,
    False,
    settings.system.gl_version_major,
    settings.system.gl_version_minor,
)
assert applied == expected, (applied, expected)
print("ok")
"""


def test_interface_applies_panda3d_settings_before_a_window_opens():
    """The settings once applied on ``import pooltool`` are applied by the interface"""
    assert _run(INTERFACE_SETTINGS).strip().endswith("ok")


SCRIPT_SETTINGS_WIN = """
import pooltool as pt
from panda3d.core import ConfigVariableBool, ConfigVariableInt, loadPrcFileData

loadPrcFileData("", "sync-video #t")
loadPrcFileData("", "win-size 640 400")
from pooltool.ani import animate  # noqa: F401  (pt.show imports it)

win_size = ConfigVariableInt("win-size")
assert ConfigVariableBool("sync-video").get_value() is True
assert (win_size.get_word(0), win_size.get_word(1)) == (640, 400)
# What the script did not set still comes from pooltool's settings.
assert ConfigVariableBool("fullscreen").get_value() is False
print("ok")
"""


def test_a_scripts_panda3d_settings_after_import_pooltool_win():
    """E2.6: as upstream, settings a script loads after ``import pooltool`` are kept"""
    assert _run(SCRIPT_SETTINGS_WIN).strip().endswith("ok")
