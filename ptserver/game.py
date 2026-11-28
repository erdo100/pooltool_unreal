"""Game logic behind ``new_game``, ``place_cue_ball``, ``call_shot`` and ``shoot``.

Owner: package A2. All five game types, with pooltool's rulesets unchanged.

pooltool is imported at the top on purpose: :func:`ptserver.server.install_handlers`
imports this module before the server listens, so pooltool is fully imported on one
thread before the warm-up thread and the handlers use it. (Importing it from two
threads at once fails on pooltool's circular imports.)

Skeleton status (A0): only the lists in ``welcome`` and the numba warm-up. The game
handlers are not registered yet, so those messages are answered with
``unknown_type`` until A2 adds them in :func:`install`.
"""

from __future__ import annotations

from typing import Any

import pooltool as pt
from pooltool.game.datatypes import GameType
from pooltool.objects.table.collection import TableName
from ptserver.server import Connection, Server
from ptserver.trajectory import encode_shot


def install(server: Server) -> None:
    """Register the game handlers on ``server``"""
    server.welcome_fields.append(_welcome_fields)


def warm_up() -> None:
    """Compile pooltool's numba functions before the first shot

    Runs in a worker thread while Unreal loads.
    """
    encode_shot(pt.simulate(pt.System.example()))


def _welcome_fields(conn: Connection) -> dict[str, Any]:
    return {
        "game_types": [game_type.name for game_type in GameType],
        "tables": [table.name for table in TableName],
    }


__all__ = ["install", "warm_up"]
