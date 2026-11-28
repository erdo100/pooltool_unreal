"""Reference values of pooltool's CueAvoid for the C4 tests (PtCueAvoidTests.cpp).

Run from the repository root with the repository venv, pooltool from this checkout::

    PYTHONNOUSERSITE=1 PYTHONPATH=. python make_cue_avoid_reference.py PtCueAvoidReference.inl
    (the script and the .inl are in ue/PoolToolUE/Source/PoolToolUE/Private/Cue/Tests/)

Writes the table the test compares against (one row per scenario, values computed by pooltool).

Builds the same Panda3D scene graph pooltool builds in aim mode (cue_stick_focus >
cue_stick > cue_stick_model, cushion planes, ball capsules, the flat cue segment), runs a
real CollisionTraverser, and feeds the entries to pooltool's own CueAvoid methods.
"""

import json
import sys
from types import SimpleNamespace

import numpy as np
from panda3d.core import (
    CollisionCapsule,
    CollisionHandlerQueue,
    CollisionNode,
    CollisionPlane,
    CollisionSegment,
    CollisionTraverser,
    NodePath,
    Plane,
    Point3,
    Vec3,
)

import pooltool.ani.collision as collision
from pooltool.objects.cue.datatypes import CUE_SPECS, PrebuiltCueSpecs
from pooltool.objects.table.collection import TableName
from pooltool.objects.table.datatypes import Table
from pooltool.physics.utils import tip_center_offset

# Model length: extent of the glb along the cue axis, from the accessor bounds.
MODEL_LENGTH = {
    "POOL": 0.8200384378433228 + 0.9912694096565247,
    "SNOOKER": 1.470795750617981,
}
CUE_SPEC = {
    "POOL": CUE_SPECS[PrebuiltCueSpecs.POOL_GENERIC],
    "SNOOKER": CUE_SPECS[PrebuiltCueSpecs.SNOOKER_GENERIC],
    "BILLIARD": CUE_SPECS[PrebuiltCueSpecs.BILLIARD_GENERIC],
}


class BoundsStub:
    def __init__(self, length):
        self.length = length

    def get_tight_bounds(self):
        return (Point3(0, 0, 0), Point3(self.length, 0, 0))


def scenario(s):
    table = Table.prebuilt(TableName[s["table"]])
    specs = CUE_SPEC[s["cue"]]
    length = MODEL_LENGTH["SNOOKER" if s["cue"] == "SNOOKER" else "POOL"]
    R = s["ball_radius"]

    render = NodePath("render")
    scene = render.attachNewNode("scene")
    table_np = scene.attachNewNode("table")

    for cid in ["3", "9", "12", "18"]:
        cushion = table.cushion_segments.linear[cid]
        x1, y1, z1 = cushion.p1
        n = cushion.get_normal_xy(np.array([*table.center, 0.0]))
        cn = table_np.attachNewNode(CollisionNode(f"cushion_cplane_{cid}"))
        cn.node().addSolid(CollisionPlane(Plane(Vec3(*n), Point3(x1, y1, z1))))

    balls = {"cue": SimpleNamespace(params=SimpleNamespace(R=R))}
    all_balls = {"cue": s["cue_ball"]}
    for bid, pos in s["others"].items():
        all_balls[bid] = pos
        balls[bid] = SimpleNamespace(params=SimpleNamespace(R=R))
    for bid, pos in all_balls.items():
        bn = table_np.attachNewNode(f"ball_{bid}")
        bn.setPos(pos[0], pos[1], R)
        cn = bn.attachNewNode(CollisionNode(f"ball_csphere_{bid}"))
        cn.node().addSolid(CollisionCapsule(0, 0, -R, 0, 0, R, specs.shaft_radius_at_tip + R))

    focus = table_np.attachNewNode("cue_stick_focus")
    stick = table_np.attachNewNode("cue_stick")
    model = NodePath("cue_stick_model")
    model.reparentTo(stick)
    model.setPos(R, 0, 0)
    stick.reparentTo(focus)
    focus.setPos(s["cue_ball"][0], s["cue_ball"][1], R)
    focus.setH(s["phi"] + 180)
    focus.setR(-s["theta"])
    off = tip_center_offset(np.array([s["a"], s["b"]]), specs.tip_radius, R)
    stick.setY(-off[0] * R)
    stick.setZ(off[1] * R)

    cseg = model.attachNewNode(CollisionNode("cue_cseg"))
    cseg.node().addSolid(CollisionSegment(0, 0, 0, length, 0, 0))
    cseg.node().set_into_collide_mask(0)

    cue = SimpleNamespace(cue_ball_id="cue", specs=specs)
    active = SimpleNamespace(cue=cue, balls=balls, table=table)
    collision.multisystem = SimpleNamespace(active=active)
    collision.Global = SimpleNamespace(render=render)
    stubs = {"cue_stick": BoundsStub(length)}
    collision.visual = SimpleNamespace(
        cue=SimpleNamespace(get_node=lambda name: stubs[name]), balls={}
    )

    ca = collision.CueAvoid()
    ca.avoid_nodes = {
        "scene": scene,
        "cue_collision_node": cseg,
        "cue_stick_model": model,
        "cue_stick": stick,
        "cue_stick_focus": focus,
    }
    ca.collision_handler = CollisionHandlerQueue()
    trav = CollisionTraverser()
    trav.addCollider(cseg, ca.collision_handler)

    # collision_task, as pooltool runs it each frame
    cseg.setR(-focus.getR())
    trav.traverse(render)
    entries = list(ca.collision_handler.entries)
    best = 0.0
    seen = []
    for e in entries:
        v = ca.process_collision(e)
        seen.append((e.get_into_node().name, float(v)))
        best = max(best, v)
    tip = scene.getRelativePoint(model, Point3(0, 0, 0))
    butt = scene.getRelativePoint(model, Point3(length, 0, 0))
    return {
        "min_theta": float(best),
        "tip": [float(tip[0]), float(tip[1]), float(tip[2])],
        "butt": [float(butt[0]), float(butt[1]), float(butt[2])],
        "entries": seen,
    }


def main():
    ball_r = 0.028575
    S = []

    def add(name, **kw):
        d = dict(
            name=name,
            table="SEVEN_FOOT_SHOWOOD",
            cue="POOL",
            ball_radius=ball_r,
            cue_ball=[0.5, 0.5],
            phi=90.0,
            theta=0.0,
            a=0.0,
            b=0.0,
            others={},
        )
        d.update(kw)
        S.append(d)

    add("open_table_center", cue_ball=[0.495, 0.99], theta=0.0)
    add("head_rail_level", cue_ball=[0.5, 0.5], theta=0.0)
    add("head_rail_5deg", cue_ball=[0.5, 0.5], theta=5.0)
    add("head_rail_top_spin", cue_ball=[0.5, 0.5], theta=0.0, b=0.5)
    add("head_rail_draw", cue_ball=[0.5, 0.5], theta=0.0, b=-0.6)
    add("head_rail_side_spin", cue_ball=[0.5, 0.5], theta=3.0, a=0.5, b=0.2)
    add("near_head_rail", cue_ball=[0.5, 0.15], theta=0.0)
    add("near_head_rail_theta12", cue_ball=[0.5, 0.15], theta=12.0, a=-0.4)
    add("at_head_rail", cue_ball=[0.3, 0.06], theta=0.0)
    add("tip_beyond_plane", cue_ball=[0.5, 0.02], theta=0.0)
    add("diagonal_corner", cue_ball=[0.9, 0.1], phi=60.0, theta=0.0)
    add("diagonal_corner_theta8", cue_ball=[0.9, 0.1], phi=60.0, theta=8.0, a=0.3, b=-0.2)
    add("left_rail", cue_ball=[0.12, 1.0], phi=0.0, theta=0.0)
    add("right_rail", cue_ball=[0.85, 1.0], phi=180.0, theta=6.0, b=0.3)
    add("foot_rail", cue_ball=[0.5, 1.9], phi=270.0, theta=0.0)
    add("corner_two_rails", cue_ball=[0.1, 0.1], phi=45.0, theta=0.0)
    add(
        "ball_behind_in_line",
        cue_ball=[0.5, 1.2],
        phi=90.0,
        theta=0.0,
        others={"1": [0.5, 1.0]},
    )
    add(
        "ball_behind_in_line_theta10",
        cue_ball=[0.5, 1.2],
        phi=90.0,
        theta=10.0,
        others={"1": [0.5, 1.0]},
    )
    add(
        "ball_behind_close",
        cue_ball=[0.5, 1.2],
        phi=90.0,
        theta=0.0,
        others={"1": [0.5, 1.12]},
    )
    add(
        "ball_behind_offset",
        cue_ball=[0.5, 1.2],
        phi=90.0,
        theta=0.0,
        others={"1": [0.54, 1.0]},
    )
    add(
        "ball_behind_offset_spin",
        cue_ball=[0.5, 1.2],
        phi=90.0,
        theta=4.0,
        a=0.5,
        b=-0.3,
        others={"1": [0.54, 1.0]},
    )
    add(
        "ball_beside_clear",
        cue_ball=[0.5, 1.2],
        phi=90.0,
        theta=0.0,
        others={"1": [0.6, 1.0]},
    )
    add(
        "ball_in_front_ignored",
        cue_ball=[0.5, 1.2],
        phi=90.0,
        theta=0.0,
        others={"1": [0.5, 1.5]},
    )
    add(
        "ball_diagonal",
        cue_ball=[0.6, 1.2],
        phi=45.0,
        theta=2.0,
        others={"5": [0.51, 1.1], "6": [0.8, 1.5]},
    )
    add(
        "two_blockers",
        cue_ball=[0.5, 1.4],
        phi=90.0,
        theta=0.0,
        others={"1": [0.5, 1.1], "2": [0.52, 0.8]},
    )
    add(
        "snooker_cue_snooker_table",
        table="SNOOKER_GENERIC",
        cue="SNOOKER",
        ball_radius=0.026195,
        cue_ball=[0.9, 0.3],
        phi=90.0,
        theta=0.0,
        b=0.2,
    )
    add(
        "snooker_cue_blocker",
        table="SNOOKER_GENERIC",
        cue="SNOOKER",
        ball_radius=0.026195,
        cue_ball=[0.9, 1.0],
        phi=90.0,
        theta=3.0,
        others={"1": [0.91, 0.8]},
    )
    add(
        "billiard_table",
        table="BILLIARD_WIP",
        cue="BILLIARD",
        ball_radius=0.03075,
        cue_ball=[0.71, 0.4],
        phi=90.0,
        theta=0.0,
        a=-0.3,
    )
    add(
        "billiard_blocker",
        table="BILLIARD_WIP",
        cue="BILLIARD",
        ball_radius=0.03075,
        cue_ball=[0.71, 1.4],
        phi=100.0,
        theta=1.0,
        others={"yellow": [0.7, 1.2], "red": [0.3, 1.3]},
    )

    for s in S:
        s["expected"] = scenario(s)
        e = s["expected"]
        print(
            f"{s['name']:32s} min_theta={e['min_theta']:9.5f}  tip=({e['tip'][0]:.5f},{e['tip'][1]:.5f},{e['tip'][2]:.5f}) {e['entries']}",
            file=sys.stderr,
        )
    write_inl(S, sys.argv[1] if len(sys.argv) > 1 else None)


def write_inl(scenarios, path):
    lines = [
        "// Generated by make_cue_avoid_reference.py from pooltool's own CueAvoid (Panda3D collision",
        "// solids, pooltool/ani/collision.py). Do not edit; rerun the script.",
        "// Columns: name, table, cue kind, ball radius (m), cue ball x y (m), phi, theta, a, b,",
        "// other balls {x, y}, pooltool's min_theta (degrees), tip x y z and butt x y z (m).",
    ]
    for s in scenarios:
        e = s["expected"]
        others = ", ".join(f"{{{p[0]!r}, {p[1]!r}}}" for p in s["others"].values())
        lines.append(
            "{TEXT(%s), TEXT(%s), TEXT(%s), %r, %r, %r, %r, %r, %r, %r, {%s}, %r, %r, %r, %r, %r, %r, %r},"
            % (
                json.dumps(s["name"]),
                json.dumps(s["table"]),
                json.dumps(s["cue"]),
                s["ball_radius"],
                s["cue_ball"][0],
                s["cue_ball"][1],
                s["phi"],
                s["theta"],
                s["a"],
                s["b"],
                others,
                round(e["min_theta"], 6),
                round(e["tip"][0], 6),
                round(e["tip"][1], 6),
                round(e["tip"][2], 6),
                round(e["butt"][0], 6),
                round(e["butt"][1], 6),
                round(e["butt"][2], 6),
            )
        )
    text = "\n".join(lines) + "\n"
    if path:
        with open(path, "w", newline="\n") as f:
            f.write(text)
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
