"""Shot history, persistence, resume after a server restart, and ``replay``.

Owner: package A6 (it merges A2's branch first and builds on its game state).

Skeleton status (A0): nothing registered yet.
"""

from __future__ import annotations

from ptserver.server import Server


def install(server: Server) -> None:
    """Register the session handlers (``replay``) on ``server``"""


__all__ = ["install"]
