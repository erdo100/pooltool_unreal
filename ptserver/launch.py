"""Start Unreal as a client of a ptserver (viewer and export mode).

Owner: package A7 (A8 uses it). In game mode Unreal starts the server instead, so
nothing here runs.

Unreal's command line (``ue_port/CONTRACT.md``, "Transport")::

    <exe> [<project.uproject> -game] -PtServer=ws://127.0.0.1:<port> -PtMode=<mode>

Where Unreal is: the ``executable`` argument, else the environment variable
``POOLTOOL_UNREAL_EXE``. For an editor build (``UnrealEditor.exe``) the project file
comes from ``project`` or ``POOLTOOL_UNREAL_PROJECT``.

Skeleton status (A0): the command line is built; nothing has been launched for real
(Unreal is not installed yet).
"""

from __future__ import annotations

import os
import subprocess
from collections.abc import Sequence
from pathlib import Path

from ptserver import protocol as P

EXE_VARIABLE = "POOLTOOL_UNREAL_EXE"
PROJECT_VARIABLE = "POOLTOOL_UNREAL_PROJECT"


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
    exe = executable if executable is not None else os.environ.get(EXE_VARIABLE)
    if not exe:
        raise FileNotFoundError(
            f"where is Unreal? Pass executable= or set {EXE_VARIABLE}"
        )
    command = [str(exe)]
    project = project if project is not None else os.environ.get(PROJECT_VARIABLE)
    if project:
        command += [str(Path(project)), "-game"]
    command += [f"-PtServer={server_url}", f"-PtMode={mode}", *extra_args]
    return command


def launch_unreal(
    server_url: str,
    mode: str,
    *,
    executable: str | os.PathLike[str] | None = None,
    project: str | os.PathLike[str] | None = None,
    extra_args: Sequence[str] = (),
) -> subprocess.Popen[bytes]:
    """Start Unreal as a client of ``server_url`` and return its process"""
    return subprocess.Popen(
        unreal_command(
            server_url,
            mode,
            executable=executable,
            project=project,
            extra_args=extra_args,
        )
    )


__all__ = ["EXE_VARIABLE", "PROJECT_VARIABLE", "launch_unreal", "unreal_command"]
