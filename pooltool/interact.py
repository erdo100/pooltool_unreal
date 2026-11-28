"""An endpoint for classes that enable interaction."""

from __future__ import annotations

import os
from typing import TYPE_CHECKING, Any

if TYPE_CHECKING:
    from pooltool.ani.animate import Game, ShotViewer

BACKENDS = ("panda3d", "unreal")
"""The front ends :func:`show` can open."""

BACKEND_VARIABLES = ("POOLTOOL_VIEWER", "POOLTOOL_FRONTEND")
"""Environment variables that choose the front end of :func:`show` when its
``backend`` argument is not given, looked up in this order."""

_shot_viewer: ShotViewer | None = None


def show(*args, backend: str | None = None, **kwargs):
    """Opens the interactive interface for one or more shots.

    Important:
        For instructions on how to use the interactive interface, see :doc:`The
        Interface </getting_started/interface>`.

    Args:
        shot_or_shots:
            The shot or collection of shots to visualize. This can be a single
            :class:`pooltool.system.System` object or a
            :class:`pooltool.system.MultiSystem` object containing
            multiple systems.

            Note:
                If a multisystem is passed, the systems can be scrolled through by
                pressing *n* (next) and *p* (previous). When using :func:`show`,
                press *Enter* to toggle parallel visualization mode where all systems
                play simultaneously with reduced opacity except the active one. In
                parallel mode, use *n* and *p* to change which system has full opacity.
                Note that parallel visualization is only available in :func:`show`
                and not when playing the game through the CLI ``run-pooltool``.
        title:
            The title to display in the visualization. Defaults to an empty string.
        camera_state:
            The initial camera state that the visualization is rendered with.
        backend:
            The front end: ``"panda3d"`` (pooltool's own window) or ``"unreal"``
            (the Unreal Engine viewer, ``ptserver.viewer.show``, which takes
            further keyword arguments). If not given, the environment variable
            ``POOLTOOL_VIEWER`` decides, then ``POOLTOOL_FRONTEND``; if neither is
            set, ``"panda3d"``.

    Example:

        This example visualizes a single shot.

        >>> import pooltool as pt
        >>> system = pt.System.example()

        Make sure the shot is simulated, otherwise it will make for a boring
        visualization:

        >>> pt.simulate(system, inplace=True)

        Now visualize the shot:

        >>> pt.show(system)

        (Press *escape* to exit the interface and continue script execution)
    """
    if _backend(backend) == "unreal":
        try:
            from ptserver.viewer import show as show_in_unreal
        except ModuleNotFoundError as exc:
            raise ModuleNotFoundError(
                "backend 'unreal' needs the ptserver package of pooltool_unreal and "
                f"its requirements (ptserver/requirements.txt): {exc}",
                name=exc.name,
            ) from exc
        show_in_unreal(*args, **kwargs)
        return

    from pooltool.ani.animate import ShotViewer

    global _shot_viewer

    if _shot_viewer is None:
        _shot_viewer = ShotViewer()

    _shot_viewer.show(*args, **kwargs)


def _backend(backend: str | None) -> str:
    """The front end chosen by ``backend``, else by the environment"""
    source = "backend"
    if backend is None:
        for variable in BACKEND_VARIABLES:
            value = os.environ.get(variable, "").strip()
            if value:
                backend, source = value, variable
                break
        else:
            return "panda3d"
    if backend.lower() not in BACKENDS:
        raise ValueError(
            f"{source}={backend!r} is not a front end; expected one of "
            f"{', '.join(BACKENDS)}"
        )
    return backend.lower()


def __getattr__(name: str) -> Any:
    # Panda3D is imported on first use, so that importing this module does not load it
    if name in ("Game", "ShotViewer"):
        from pooltool.ani import animate

        return getattr(animate, name)
    raise AttributeError(f"module {__name__!r} has no attribute {name!r}")


__all__ = [
    "Game",
    "show",
]
