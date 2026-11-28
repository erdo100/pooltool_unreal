"""Helpers for Python scripts that start this Unreal project (wave D, integrator).

``viewer_check.py`` and ``export_check.py`` use them; later checks can too. They find
the engine like ``common.ps1`` does, start the project as an uncooked game through
``UnrealEditor-Cmd.exe <project> -game`` (no packaging needed), and hold the tools'
locks (``ue-build``, then ``gpu``; ``WAVE_C.md`` section 3) through ``lock.ps1``, with
this Python process as the holder, so a crashed script frees them by itself.

Run the scripts with the checkout's venv Python from the checkout root, with
``PYTHONNOUSERSITE=1``.
"""

from __future__ import annotations

import os
import re
import subprocess
import sys
from collections.abc import Iterator
from contextlib import contextmanager
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
REPO_ROOT = TOOLS_DIR.parent.parent
PROJECT_DIR = REPO_ROOT / "ue" / "PoolToolUE"
PROJECT = PROJECT_DIR / "PoolToolUE.uproject"
LOG_DIR = PROJECT_DIR / "Saved" / "Logs" / "tools"
SCREENSHOT_DIR = PROJECT_DIR / "Saved" / "Screenshots"
ENGINE_VERSION = "5.8"

OFFSCREEN_ARGS = (
    "-RenderOffscreen",
    "-windowed",
    "-ForceRes",  # else Unreal shrinks a window larger than the desktop's work area
    "-unattended",
    "-nosplash",
    "-NoSound",
    "-NoLiveCoding",
)
"""What the tools pass to a game that must not open a window (as ``screenshot.ps1``)."""


def engine_root() -> Path:
    """``POOLTOOL_UE_ENGINE``, else the registry entry of Unreal 5.8, else its default folder"""
    override = os.environ.get("POOLTOOL_UE_ENGINE")
    if override:
        return Path(override)
    if sys.platform == "win32":
        import winreg

        try:
            key = winreg.OpenKey(
                winreg.HKEY_LOCAL_MACHINE,
                rf"SOFTWARE\EpicGames\Unreal Engine\{ENGINE_VERSION}",
            )
            folder, _ = winreg.QueryValueEx(key, "InstalledDirectory")
            if folder and Path(folder).is_dir():
                return Path(folder)
        except OSError:
            pass
    return Path(rf"C:\Program Files\Epic Games\UE_{ENGINE_VERSION}")


def editor_cmd_exe() -> Path:
    """``UnrealEditor-Cmd.exe``: runs the project as a game with ``-game`` (uncooked)"""
    return engine_root() / "Engine" / "Binaries" / "Win64" / "UnrealEditor-Cmd.exe"


_packaged_exe: Path | None = None
"""Set by :func:`use_packaged_game`: the packaged ``PoolToolUE.exe`` to start instead."""


def use_packaged_game(exe: Path) -> None:
    """Start the packaged game ``exe`` (no project) instead of the uncooked project

    The checks' ``--exe`` option (wave E); ``POOLTOOL_UNREAL_EXE`` does the same.
    """
    global _packaged_exe
    exe = Path(exe).resolve()
    if not exe.is_file():
        raise FileNotFoundError(exe)
    _packaged_exe = exe


def game_executable() -> Path:
    """What starts the game: the packaged exe if one was chosen, else ``UnrealEditor-Cmd.exe``"""
    if _packaged_exe is None and os.environ.get("POOLTOOL_UNREAL_EXE"):
        use_packaged_game(Path(os.environ["POOLTOOL_UNREAL_EXE"]))
    return _packaged_exe if _packaged_exe is not None else editor_cmd_exe()


def game_project() -> Path | None:
    """The project to pass with ``-game``; none for a packaged game"""
    game_executable()
    return None if _packaged_exe is not None else PROJECT


def screenshot_args(
    png: Path,
    wait_log: str,
    *,
    count: int = 1,
    interval: float = 1.0,
    seconds: float = 2.0,
    frames: int = 30,
    resolution: tuple[int, int] = (1280, 720),
) -> list[str]:
    """Arguments for the game's screenshot subsystem (``Private/Core/PtScreenshotSubsystem``)

    ``wait_log`` must not contain spaces: a Python command line quotes such an argument
    as a whole, and Unreal would then read the value only up to the first space.
    """
    if re.search(r"\s", wait_log):
        raise ValueError(f"the wait text must not contain whitespace: {wait_log!r}")
    width, height = resolution
    return [
        f"-ResX={width}",
        f"-ResY={height}",
        f"-PtShot={png}",
        f"-PtShotWaitLog={wait_log}",
        f"-PtShotCount={count}",
        f"-PtShotInterval={interval}",
        f"-PtShotSeconds={seconds}",
        f"-PtShotFrames={frames}",
        "-PtShotTimeout=240",
    ]


def log_problems(log_file: Path) -> list[str]:
    """The game's own warnings and errors (``LogPoolTool``), fatal lines and GPU device
    losses (``DXGI_ERROR``)"""
    if not log_file.is_file():
        return [f"no log at {log_file}"]
    pattern = re.compile(
        r"LogPoolTool: (Warning|Error)|Fatal error|Assertion failed|DXGI_ERROR"
    )
    with open(log_file, encoding="utf-8", errors="replace") as fp:
        return [line.rstrip() for line in fp if pattern.search(line)]


def log_lines(log_file: Path, needle: str) -> list[str]:
    if not log_file.is_file():
        return []
    with open(log_file, encoding="utf-8", errors="replace") as fp:
        return [line.rstrip() for line in fp if needle in line]


def _lock_tool(*args: str) -> str:
    command = [
        "powershell",
        "-NoProfile",
        "-ExecutionPolicy",
        "Bypass",
        "-File",
        str(TOOLS_DIR / "lock.ps1"),
        *args,
    ]
    done = subprocess.run(command, capture_output=True, text=True, check=False)
    if done.returncode != 0:
        raise RuntimeError(
            f"lock.ps1 {' '.join(args)} failed: {done.stdout}{done.stderr}"
        )
    return done.stdout.strip()


@contextmanager
def tool_locks(
    note: str, pools: tuple[str, ...] = ("ue-build", "gpu")
) -> Iterator[None]:
    """Hold the tools' locks (in this order) for this process while the block runs"""
    slots: list[str] = []
    try:
        for pool in pools:
            out = _lock_tool(
                "acquire", "-Pool", pool, "-HolderPid", str(os.getpid()), "-Note", note
            )
            slots.append(out.splitlines()[-1].strip())
        yield
    finally:
        for slot in reversed(slots):
            try:
                _lock_tool("release", "-Slot", slot)
            except RuntimeError as exc:
                print(f"warning: {exc}", file=sys.stderr)


__all__ = [
    "LOG_DIR",
    "OFFSCREEN_ARGS",
    "PROJECT",
    "REPO_ROOT",
    "SCREENSHOT_DIR",
    "editor_cmd_exe",
    "engine_root",
    "game_executable",
    "game_project",
    "log_lines",
    "log_problems",
    "screenshot_args",
    "tool_locks",
    "use_packaged_game",
]
