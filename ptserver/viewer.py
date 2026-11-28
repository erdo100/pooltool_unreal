"""Viewer mode: ``pt.show()`` on Unreal.

Owner: package A7. :func:`show` starts a server in this process
(:func:`ptserver.server.serve_in_background`), launches Unreal
(:func:`ptserver.launch.launch_unreal`), sends one ``show`` request and returns when
Unreal answers it with ``ack`` (the user closed the viewer).

Skeleton status (A0): signature only.
"""

from __future__ import annotations

from typing import Any

from ptserver.server import Server


def show(
    shot_or_shots: Any,
    title: str = "",
    camera_state: Any = None,
    *,
    parallel: bool = False,
) -> None:
    """Show a ``System`` or ``MultiSystem`` in Unreal; blocks until the user closes it

    Same arguments as ``pooltool.show``, plus ``parallel`` (start in parallel mode).
    """
    raise NotImplementedError("the Unreal viewer is package A7's to write")


def install(server: Server) -> None:
    """Viewer mode needs no handlers for Unreal's requests so far"""


__all__ = ["install", "show"]
