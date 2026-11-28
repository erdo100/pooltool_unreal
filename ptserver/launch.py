"""Start Unreal as a client of a ptserver (viewer and export mode).

Owner: package A7 (A8 uses it). In game mode Unreal starts the server instead, so
nothing here runs.

Unreal's command line (``ue_port/CONTRACT.md``, "Transport")::

    <exe> [<project.uproject> -game] -PtServer=ws://127.0.0.1:<port> -PtMode=<mode>

Where Unreal is: the ``executable`` argument, else the environment variable
``POOLTOOL_UNREAL_EXE``. For an editor build (``UnrealEditor.exe``) the project file
comes from ``project`` or ``POOLTOOL_UNREAL_PROJECT``.

A Python script (``.py``) may stand in for Unreal: it runs with the Python that runs
this module and gets the same arguments. The tests use that for a fake Unreal, and a
developer can use it for a debug client.

Export mode renders offscreen: Unreal gets :data:`EXPORT_ARGS` as well (wave D, asked for
by C14), since its window exists before any game code could hide it. A script that stands
in for Unreal does not get them.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from collections.abc import Sequence
from pathlib import Path

from ptserver import protocol as P

EXE_VARIABLE = "POOLTOOL_UNREAL_EXE"
PROJECT_VARIABLE = "POOLTOOL_UNREAL_PROJECT"

EXPORT_ARGS = ("-RenderOffscreen", "-unattended", "-nosplash", "-NoSound")
"""Added to Unreal's command line in export mode (no window, no dialogs, no sound),
each unless ``extra_args`` already has it."""


def unreal_executable(executable: str | os.PathLike[str] | None = None) -> str:
    """The Unreal executable: ``executable``, else ``POOLTOOL_UNREAL_EXE``

    Raises:
        FileNotFoundError: neither is set.
    """
    exe = executable if executable is not None else os.environ.get(EXE_VARIABLE)
    if not exe:
        raise FileNotFoundError(
            f"where is Unreal? Pass executable= or set {EXE_VARIABLE} to the "
            f"packaged game's .exe (or to UnrealEditor.exe, with {PROJECT_VARIABLE} "
            "set to the .uproject file)"
        )
    return str(exe)


def unreal_command(
    server_url: str,
    mode: str,
    *,
    executable: str | os.PathLike[str] | None = None,
    project: str | os.PathLike[str] | None = None,
    extra_args: Sequence[str] = (),
) -> list[str]:
    """The command line that starts Unreal as a client of ``server_url``

    Raises:
        FileNotFoundError: no executable given and ``POOLTOOL_UNREAL_EXE`` unset.
        ValueError: unknown mode, or a server URL that is not on 127.0.0.1.
    """
    if mode not in P.MODES:
        raise ValueError(f"unknown mode {mode!r}")
    if not server_url.startswith(f"ws://{P.HOST}:"):
        raise ValueError(f"the server must be on ws://{P.HOST}, got {server_url!r}")
    exe = unreal_executable(executable)
    script = _is_python_script(exe)
    command = [sys.executable, exe] if script else [exe]
    project = project if project is not None else os.environ.get(PROJECT_VARIABLE)
    if project:
        command += [str(Path(project)), "-game"]
    command += [f"-PtServer={server_url}", f"-PtMode={mode}", *extra_args]
    if mode == P.Mode.EXPORT and not script:
        given = {arg.lower() for arg in extra_args}
        command += [arg for arg in EXPORT_ARGS if arg.lower() not in given]
    return command


def launch_unreal(
    server_url: str,
    mode: str,
    *,
    executable: str | os.PathLike[str] | None = None,
    project: str | os.PathLike[str] | None = None,
    extra_args: Sequence[str] = (),
) -> subprocess.Popen[bytes]:
    """Start Unreal as a client of ``server_url`` and return its process

    Raises:
        FileNotFoundError: no executable given and ``POOLTOOL_UNREAL_EXE`` unset, or
            the executable does not exist.
        ValueError: as :func:`unreal_command`.
    """
    command = unreal_command(
        server_url,
        mode,
        executable=executable,
        project=project,
        extra_args=extra_args,
    )
    exe = unreal_executable(executable)
    if not Path(exe).is_file() and shutil.which(exe) is None:
        source = "executable=" if executable is not None else EXE_VARIABLE
        raise FileNotFoundError(f"Unreal not found: {exe!r} (from {source})")
    return subprocess.Popen(command)


def _is_python_script(exe: str) -> bool:
    return Path(exe).suffix.lower() == ".py"


__all__ = [
    "EXE_VARIABLE",
    "EXPORT_ARGS",
    "PROJECT_VARIABLE",
    "launch_unreal",
    "unreal_command",
    "unreal_executable",
]
