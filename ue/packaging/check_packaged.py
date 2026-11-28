"""End-to-end check of the packaged game, run from a copy outside the repository (wave E5).

From the checkout root, with any Python 3 (standard library only)::

    python ue\\packaging\\check_packaged.py                 # the whole check
    python ue\\packaging\\check_packaged.py --launches 0    # without the repeated launches
    python ue\\packaging\\check_packaged.py --types NINEBALL --shots 2

The packaged folder (``ue\\PoolToolUE\\Packaged\\Windows``, or ``--stage``) is copied to a
fresh folder under the temp directory, so nothing depends on the checkout, and removed at
the end (``--keep`` leaves it). Then:

1. For each game type an autoplayed game (``-PtAutoplay=<shots> -PtGameType=<TYPE>``,
   offscreen, from the main menu, with the bundled Python) with a screenshot at the end;
   the log is checked for ``LogPoolTool`` warnings and errors and fatal lines. The first
   game is the cold start (numba cache of the new place), the next ones are warm.
2. A second start of the first game type, to compare with the cold one.
3. ``--launches`` launches in a row (one autoplayed shot each) to count crashes in the
   first frames (``DXGI_ERROR_DEVICE_HUNG`` of wave D).

``viewer_check.py`` and ``export_check.py`` with the packaged exe are run separately, by
``run_tool_checks.py`` next to this file. Exit code 0 when every game type played, every
log is clean and no launch crashed. The script takes the ``gpu`` lock of the tools
(``ue\\tools\\lock.ps1``) while it runs, so it does not collide with other GPU users.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
TOOLS = REPO / "ue" / "tools"
DEFAULT_STAGE = REPO / "ue" / "PoolToolUE" / "Packaged" / "Windows"
GAME_TYPES = ("EIGHTBALL", "NINEBALL", "THREECUSHION", "SNOOKER", "SUMTOTHREE")

PROBLEM = re.compile(r"LogPoolTool: (Warning|Error)|Fatal error|Assertion failed|Unhandled Exception|DXGI_ERROR|Fatal|GPU crash|Crash detected")


def folder_size(path: Path) -> int:
    return sum(f.stat().st_size for f in path.rglob("*") if f.is_file())


def copy_stage(stage: Path, target: Path) -> float:
    start = time.perf_counter()
    done = subprocess.run(
        ["robocopy.exe", str(stage), str(target), "/E", "/NFL", "/NDL", "/NJH", "/NJS", "/NP", "/MT:8"],
        capture_output=True,
        check=False,
    )
    if done.returncode >= 8:
        raise RuntimeError(f"robocopy failed ({done.returncode})")
    return time.perf_counter() - start


def game_command(exe: Path, log: Path, res: tuple[int, int], extra: list[str]) -> str:
    # One string, as screenshot.ps1 builds it: Unreal reads -Name="a b" itself.
    parts = [
        f'"{exe}"',
        "-RenderOffscreen",
        "-windowed",
        "-ForceRes",
        f"-ResX={res[0]}",
        f"-ResY={res[1]}",
        "-unattended",
        "-nosplash",
        "-NoSound",
        f'-abslog="{log}"',
        *extra,
    ]
    return " ".join(parts)


def run_game(command: str, timeout: float) -> tuple[int | None, float]:
    """Run to the end; the exit code (None when it had to be killed) and the seconds."""
    start = time.perf_counter()
    process = subprocess.Popen(command, creationflags=subprocess.CREATE_NO_WINDOW)
    try:
        code: int | None = process.wait(timeout)
    except subprocess.TimeoutExpired:
        subprocess.run(["taskkill.exe", "/PID", str(process.pid), "/T", "/F"], capture_output=True, check=False)
        code = None
    return code, time.perf_counter() - start


def log_text(log: Path) -> str:
    return log.read_text(encoding="utf-8", errors="replace") if log.is_file() else ""


def autoplay_game(
    exe: Path, out: Path, game_type: str, shots: int, res: tuple[int, int], label: str, timeout: float
) -> dict:
    log = out / f"game_{game_type}_{label}.log"
    png = out / f"game_{game_type}_{label}.png"
    extra = [
        f"-PtAutoplay={shots}",
        f"-PtGameType={game_type}",
        f'-PtShot="{png}"',
        '-PtShotWaitLog="[Game] autoplay snapshot"',
        "-PtShotEachLog",
        f"-PtShotCount={shots + 2}",
        "-PtShotFrames=2",
        "-PtShotSeconds=0",
        f"-PtShotTimeout={int(timeout) - 30}",
    ]
    code, seconds = run_game(game_command(exe, log, res, extra), timeout)
    text = log_text(log)
    problems = [line.strip() for line in text.splitlines() if PROBLEM.search(line)]
    done = re.search(r"\[Game\] autoplay done: (.*)", text)
    pngs = sorted(out.glob(f"game_{game_type}_{label}*.png"))
    return {
        "type": game_type,
        "label": label,
        "exit": code,
        "seconds": seconds,
        "done": done.group(1).strip() if done else None,
        "played": bool(re.search(rf"autoplay done: .*{shots} shot\(s\) played", text)) if done else False,
        "problems": problems,
        "pngs": [p.name for p in pngs],
        "ok": code == 0 and done is not None and not problems and bool(pngs),
    }


def launch_game(exe: Path, out: Path, index: int, res: tuple[int, int], timeout: float) -> dict:
    log = out / f"launch_{index:02d}.log"
    extra = ["-PtAutoplay=1", "-PtGameType=NINEBALL", "-PtAutoplayDelay=0.5", "-PtAutoplayQuit"]
    code, seconds = run_game(game_command(exe, log, res, extra), timeout)
    text = log_text(log)
    crashed = code != 0 or "autoplay done" not in text
    reason = ""
    if crashed:
        hung = [line.strip() for line in text.splitlines() if "DXGI_ERROR" in line or "Fatal error" in line]
        reason = hung[0] if hung else "no 'autoplay done' in the log"
    return {"index": index, "exit": code, "seconds": seconds, "crashed": crashed, "reason": reason}


def gpu_lock(pool: str, note: str) -> tuple[str, int]:
    holder = os.getpid()
    command = ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(TOOLS / "lock.ps1")]
    done = subprocess.run(
        [*command, "acquire", "-Pool", pool, "-HolderPid", str(holder), "-Note", note],
        capture_output=True,
        text=True,
        check=True,
    )
    return done.stdout.strip().splitlines()[-1].strip(), holder


def gpu_unlock(slot: str) -> None:
    subprocess.run(
        ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(TOOLS / "lock.ps1"), "release", "-Slot", slot],
        capture_output=True,
        check=False,
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--stage", type=Path, default=DEFAULT_STAGE)
    parser.add_argument("--types", nargs="+", default=list(GAME_TYPES))
    parser.add_argument("--shots", type=int, default=4)
    parser.add_argument("--res", default="1280x720")
    parser.add_argument("--launches", type=int, default=15)
    parser.add_argument("--keep", action="store_true", help="do not remove the copy")
    parser.add_argument("--out", type=Path, default=None, help="where logs and pictures go (default: Saved/Logs/tools/check_packaged, ignored by git)")
    parser.add_argument("--timeout", type=float, default=600.0, help="seconds per game")
    args = parser.parse_args(argv)
    width, height = (int(v) for v in args.res.lower().split("x"))
    res = (width, height)

    root = Path(tempfile.gettempdir()) / f"pt_e5_{uuid.uuid4().hex[:8]}"
    game = root / "game"
    out = args.out or (REPO / "ue" / "PoolToolUE" / "Saved" / "Logs" / "tools" / "check_packaged")
    out.mkdir(parents=True, exist_ok=True)
    ok = True
    lock_slots: list[str] = []
    try:
        for pool in ("ue-build", "gpu"):
            lock_slots.append(gpu_lock(pool, "check_packaged.py")[0])
        size = folder_size(args.stage)
        seconds = copy_stage(args.stage, game)
        print(f"copied {args.stage.name} ({size / 2**20:,.0f} MB) to {game} in {seconds:.1f} s")
        exe = game / "PoolToolUE.exe"
        if not exe.is_file():
            raise RuntimeError(f"no {exe}")

        results = []
        for number, game_type in enumerate(args.types):
            label = "cold" if number == 0 else "warm"
            result = autoplay_game(exe, out, game_type, args.shots, res, label, args.timeout)
            results.append(result)
            print(
                f"{game_type:13s} {label}: exit {result['exit']}, {result['seconds']:.1f} s, "
                f"{'ok' if result['ok'] else 'FAILED'}; {result['done']}"
            )
            for line in result["problems"][:5]:
                print(f"    problem: {line}")
            ok = ok and result["ok"]
        if args.types:
            again = autoplay_game(exe, out, args.types[0], args.shots, res, "second", args.timeout)
            print(
                f"{args.types[0]:13s} second start: exit {again['exit']}, {again['seconds']:.1f} s, "
                f"{'ok' if again['ok'] else 'FAILED'}"
            )
            ok = ok and again["ok"]
        if args.launches > 0:
            crashes = 0
            times = []
            for index in range(1, args.launches + 1):
                result = launch_game(exe, out, index, res, args.timeout)
                times.append(result["seconds"])
                crashes += result["crashed"]
                print(
                    f"launch {index:2d}/{args.launches}: exit {result['exit']}, {result['seconds']:.1f} s"
                    + (f", CRASH: {result['reason']}" if result["crashed"] else "")
                )
            print(f"launches: {crashes} crash(es) in {args.launches}, {min(times):.1f} to {max(times):.1f} s each")
            ok = ok and crashes == 0
    except Exception as exc:  # noqa: BLE001
        print(f"check_packaged: FAILED: {exc}")
        ok = False
    finally:
        for slot in reversed(lock_slots):
            gpu_unlock(slot)
        if not args.keep:
            shutil.rmtree(root, ignore_errors=True)
        else:
            print(f"kept {root}")
    print("check_packaged: ok" if ok else "check_packaged: FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
