"""One autoplayed game per game type with the real server, checked from its log (wave E).

From the checkout root, with the venv's Python and ``PYTHONNOUSERSITE=1``::

    .venv\\Scripts\\python.exe ue\\tools\\autoplay_check.py
    .venv\\Scripts\\python.exe ue\\tools\\autoplay_check.py --types NINEBALL SNOOKER --shots 4
    .venv\\Scripts\\python.exe ue\\tools\\autoplay_check.py --exe <folder>\\PoolToolUE.exe

Each game starts offscreen from the main menu (``-PtAutoplay=<shots> -PtGameType=<TYPE>
-PtAutoplayQuit``), with the server the game starts itself (the checkout's venv, or the
packaged runtime with ``--exe``), and no pictures. A game passes when

- the game exits with 0 (``-PtAutoplayQuit`` exits with 1 when the autoplay failed);
- its log says ``[Game] autoplay done: <TYPE>, <shots> shot(s) played`` and has no
  ``[Game] autoplay failed`` line;
- in the pocket games at least one ball in hand was placed (every one of them opens with
  ball in hand) and, in eight-ball, at least one shot was called;
- the log has no ``LogPoolTool`` warning or error, no fatal line and no ``DXGI_ERROR``.

Before wave E the only end-to-end check was ``screenshot.ps1 -EachLog``, which wrote its
pictures and exited 0 even when the game never started (the autoplay pads its snapshot
lines). Holds the tools' locks (``ue-build``, then ``gpu``). Exit code 0 when every game
passed.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
import time
from pathlib import Path

import pt_unreal

GAME_TYPES = ("EIGHTBALL", "NINEBALL", "THREECUSHION", "SNOOKER", "SUMTOTHREE")
POCKET_GAMES = ("EIGHTBALL", "NINEBALL", "SNOOKER")
DONE = re.compile(
    r"\[Game\] autoplay done: (\w+[\w ]*), (\d+) shot\(s\) played, (\d+) foul\(s\), "
    r"(\d+) ball in hand placement\(s\), (\d+) call\(s\), (\d+) pick\(s\)"
)


def play(game_type: str, shots: int, res: tuple[int, int], timeout: float) -> list[str]:
    """Run one game; the problems found (empty: it passed)"""
    log = pt_unreal.LOG_DIR / f"autoplay_check-{game_type}.log"
    log.parent.mkdir(parents=True, exist_ok=True)
    log.unlink(missing_ok=True)
    command = [str(pt_unreal.game_executable())]
    project = pt_unreal.game_project()
    if project is not None:
        command += [str(project), "-game"]
    command += [
        *pt_unreal.OFFSCREEN_ARGS,
        f"-ResX={res[0]}",
        f"-ResY={res[1]}",
        f"-abslog={log}",
        f"-PtAutoplay={shots}",
        f"-PtGameType={game_type}",
        "-PtAutoplayQuit",
    ]
    start = time.perf_counter()
    try:
        # The game's own log goes to -abslog; its console echo is not needed here.
        code: int | None = subprocess.run(
            command,
            timeout=timeout,
            check=False,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        ).returncode
    except subprocess.TimeoutExpired:
        code = None
    seconds = time.perf_counter() - start
    text = log.read_text(encoding="utf-8", errors="replace") if log.is_file() else ""
    problems: list[str] = []
    if code is None:
        problems.append(f"no end within {timeout:.0f} s")
    elif code != 0:
        problems.append(f"exit code {code}")
    problems += [
        line.strip() for line in text.splitlines() if "[Game] autoplay failed" in line
    ]
    match = DONE.search(text)
    if match is None:
        problems.append("no '[Game] autoplay done' line")
    else:
        played_type, played = match.group(1), int(match.group(2))
        placements, calls = int(match.group(4)), int(match.group(5))
        print(f"{game_type}: {match.group(0).split('done: ', 1)[1]}, {seconds:.0f} s")
        if played_type != game_type:
            problems.append(f"played {played_type}, not {game_type}")
        if played != shots:
            problems.append(f"{played} of {shots} shot(s) played")
        if game_type in POCKET_GAMES and placements < 1:
            problems.append("no ball in hand was placed")
        if game_type == "EIGHTBALL" and calls < 1:
            problems.append("no shot was called")
    problems += [
        f"log: {line}"
        for line in pt_unreal.log_problems(log)
        if "autoplay failed" not in line
    ]
    if problems:
        print(f"{game_type}: FAILED ({log})")
        for problem in problems:
            print(f"  {problem}")
    return problems


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--types", nargs="+", default=list(GAME_TYPES), choices=GAME_TYPES
    )
    parser.add_argument("--shots", type=int, default=6)
    parser.add_argument("--res", default="1280x720", help="WIDTHxHEIGHT")
    parser.add_argument("--timeout", type=float, default=600.0, help="seconds per game")
    parser.add_argument(
        "--exe", type=Path, help="a packaged PoolToolUE.exe instead of the project"
    )
    args = parser.parse_args(argv)
    if args.exe is not None:
        pt_unreal.use_packaged_game(args.exe)
    width, height = (int(v) for v in args.res.lower().split("x"))
    failed: list[str] = []
    with pt_unreal.tool_locks("autoplay_check.py"):
        for game_type in args.types:
            if play(game_type, args.shots, (width, height), args.timeout):
                failed.append(game_type)
    if failed:
        print(f"autoplay_check: FAILED ({', '.join(failed)})")
        return 1
    print(f"autoplay_check: ok ({len(args.types)} game(s), {args.shots} shot(s) each)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
