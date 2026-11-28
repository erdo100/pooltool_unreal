"""Check pt.show(backend="unreal") end to end and photograph the viewer (wave D).

From the checkout root, with the venv's Python::

    set PYTHONNOUSERSITE=1
    .venv\\Scripts\\python.exe ue\\tools\\viewer_check.py
    .venv\\Scripts\\python.exe ue\\tools\\viewer_check.py --only multisystem --res 1920x1080
    .venv\\Scripts\\python.exe ue\\tools\\viewer_check.py --interactive   # a window for a person

(Backslashes doubled above only because this is a Python docstring.)

It simulates two things with pooltool, a three-cushion shot and a MultiSystem of three
nine-ball breaks (shown in parallel mode), and hands each to ``pt.show(...,
backend="unreal")``: ptserver serves it in this process and starts this project as a
game in viewer mode (``UnrealEditor-Cmd.exe <project> -game -PtMode=viewer``, uncooked)
offscreen. The game's screenshot subsystem waits for the viewer's "show" line (it names
the title), takes ``--count`` pictures while the shots play and quits; ``pt.show``
returns when the connection closes. With ``--interactive`` the game opens a window and
``pt.show`` returns when the viewer is closed with Esc.

Pictures go to ``ue/PoolToolUE/Saved/Screenshots/<--tag>/`` (ignored by git), the game's
logs to ``Saved/Logs/tools/viewer_check-<name>.log``. The script holds the tools' locks
(``ue-build``, ``gpu``) while it runs. Exit code 0 when every picture exists and the
logs have no warning or error of the game's own.

The same launch works for any script: ``pt.show(system, backend="unreal",
executable=<UnrealEditor-Cmd.exe>, project=<PoolToolUE.uproject>)``, or set
``POOLTOOL_UNREAL_EXE`` and ``POOLTOOL_UNREAL_PROJECT`` instead.
"""

from __future__ import annotations

import argparse
import sys
import time
from pathlib import Path

import pt_unreal

import pooltool as pt


def three_cushion_shot() -> pt.System:
    """A three-cushion shot with side spin, so the cue ball goes round the table"""
    table = pt.Table.from_game_type(pt.GameType.THREECUSHION)
    balls = pt.get_rack(pt.GameType.THREECUSHION, table)
    system = pt.System(table=table, balls=balls, cue=pt.Cue(cue_ball_id="white"))
    phi = pt.aim.at_ball(system, "red", cut=25.0)
    system.cue.set_state(V0=4.0, phi=phi, theta=5.0, a=0.35, b=0.2)
    pt.simulate(system, inplace=True)
    return system


def nine_ball_breaks() -> pt.MultiSystem:
    """Three nine-ball breaks that differ in aim, for the viewer's list and parallel mode"""
    shots = pt.MultiSystem()
    for offset in (-1.0, 0.0, 1.0):
        table = pt.Table.from_game_type(pt.GameType.NINEBALL)
        balls = pt.get_rack(pt.GameType.NINEBALL, table)
        system = pt.System(table=table, balls=balls, cue=pt.Cue(cue_ball_id="cue"))
        system.cue.set_state(V0=7.0, phi=pt.aim.at_ball(system, "1") + offset, b=0.1)
        pt.simulate(system, inplace=True)
        shots.append(system)
    return shots


def show_one(
    name: str,
    shots: pt.System | pt.MultiSystem,
    *,
    parallel: bool,
    out_dir: Path,
    count: int,
    resolution: tuple[int, int],
    interactive: bool,
) -> tuple[bool, list[str]]:
    title = f"viewer-check-{name}"  # no spaces: it is the screenshot's wait text too
    log = pt_unreal.LOG_DIR / f"viewer_check-{name}.log"
    png = out_dir / f"viewer_{name}.png"
    log.parent.mkdir(parents=True, exist_ok=True)
    out_dir.mkdir(parents=True, exist_ok=True)
    expected = (
        [png]
        if count == 1
        else [out_dir / f"viewer_{name}_{i:03d}.png" for i in range(1, count + 1)]
    )
    for old in expected:
        old.unlink(missing_ok=True)

    extra = [f"-abslog={log}"]
    if interactive:
        extra += ["-windowed", f"-ResX={resolution[0]}", f"-ResY={resolution[1]}"]
    else:
        extra += list(pt_unreal.OFFSCREEN_ARGS)
        extra += pt_unreal.screenshot_args(
            png,
            title,
            count=count,
            interval=1.5,
            seconds=1.0,
            resolution=resolution,
        )
    start = time.perf_counter()
    pt.show(
        shots,
        title=title,
        parallel=parallel,
        backend="unreal",
        executable=pt_unreal.game_executable(),
        project=pt_unreal.game_project(),
        extra_args=extra,
    )
    seconds = time.perf_counter() - start
    shown = pt_unreal.log_lines(log, "[Viewer] show '")
    problems = pt_unreal.log_problems(log)
    missing = [] if interactive else [str(p) for p in expected if not p.is_file()]
    print(f"{name}: pt.show returned after {seconds:.1f} s")
    for line in shown:
        print(f"  {line.split('LogPoolTool: ', 1)[-1]}")
    for path in expected:
        if path.is_file():
            print(f"  {path}")
    for line in problems:
        print(f"  problem: {line}")
    for path in missing:
        print(f"  missing: {path}")
    ok = bool(shown) and not problems and not missing
    return ok, [str(p) for p in expected if p.is_file()]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--only", choices=("threecushion", "multisystem"))
    parser.add_argument(
        "--tag", default="viewer_check", help="folder under Saved/Screenshots"
    )
    parser.add_argument("--count", type=int, default=3, help="pictures per show")
    parser.add_argument("--res", default="1280x720", help="WIDTHxHEIGHT")
    parser.add_argument(
        "--interactive", action="store_true", help="a window, no pictures"
    )
    parser.add_argument(
        "--exe", type=Path, help="a packaged PoolToolUE.exe instead of the project"
    )
    args = parser.parse_args(argv)
    if args.exe is not None:
        pt_unreal.use_packaged_game(args.exe)
    width, height = (int(v) for v in args.res.lower().split("x"))
    out_dir = pt_unreal.SCREENSHOT_DIR / args.tag

    cases: list[tuple[str, pt.System | pt.MultiSystem, bool]] = []
    if args.only in (None, "threecushion"):
        cases.append(("threecushion", three_cushion_shot(), False))
    if args.only in (None, "multisystem"):
        cases.append(("multisystem", nine_ball_breaks(), True))

    all_ok = True
    with pt_unreal.tool_locks("viewer_check.py"):
        for name, shots, parallel in cases:
            ok, _ = show_one(
                name,
                shots,
                parallel=parallel,
                out_dir=out_dir,
                count=max(1, args.count),
                resolution=(width, height),
                interactive=args.interactive,
            )
            all_ok = all_ok and ok
    print("viewer_check: ok" if all_ok else "viewer_check: FAILED")
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())
