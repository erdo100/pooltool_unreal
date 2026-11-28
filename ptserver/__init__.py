"""pooltool's game server for the Unreal Engine front end.

Unreal talks to pooltool over a local WebSocket: pooltool simulates and referees, Unreal
draws and takes input. The wire format is fixed in ``ue_port/CONTRACT.md``.

This module stays import-light on purpose (no numpy, no pooltool, no websockets), so
``python -m ptserver`` can limit numpy's math threads before numpy is first imported.
"""

__version__ = "0.2.0"
"""0.1.0 was A0's skeleton; 0.2.0 is wave A merged (all five game types, sessions,
pocket drops, viewer and frame export). The protocol is still version 1."""

__all__ = ["__version__"]
