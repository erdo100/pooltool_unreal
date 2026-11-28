"""The system container and its associated objects"""

from typing import TYPE_CHECKING

from pooltool.system.datatypes import MultiSystem, System, multisystem

if TYPE_CHECKING:
    from pooltool.system.render import SystemRender
else:
    # SystemRender needs Panda3D, so it is imported on first use.
    def __getattr__(name: str) -> object:
        if name != "SystemRender":
            raise AttributeError(f"module {__name__!r} has no attribute {name!r}")
        from pooltool.system.render import SystemRender

        globals()[name] = SystemRender
        return SystemRender

    def __dir__() -> list[str]:
        return sorted(set(globals()) | {"SystemRender"})


__all__ = [
    "MultiSystem",
    "System",
    "SystemRender",
    "multisystem",
]
