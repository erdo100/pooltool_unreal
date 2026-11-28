"""``python -m ptserver.session_cli --session-dir DIR [server options]``

Runs the game server (``python -m ptserver``) with the folder for saved sessions chosen
on the command line. It only sets ``POOLTOOL_SESSION_DIR`` and hands everything else on,
so it imports nothing heavy before the server limits numpy's threads. An empty
``--session-dir ""`` switches saving off.

Package A6 could not add ``--session-dir`` to ``ptserver.server`` (A2 owns it); once the
integrator has, this module can go.
"""

from __future__ import annotations

import os
import sys
from collections.abc import Sequence

SESSION_DIR_ENV = "POOLTOOL_SESSION_DIR"
"""Same as :data:`ptserver.session.SESSION_DIR_ENV`, repeated to stay import-light."""


def main(argv: Sequence[str] | None = None) -> int:
    args = list(sys.argv[1:] if argv is None else argv)
    rest: list[str] = []
    i = 0
    while i < len(args):
        arg = args[i]
        if arg == "--session-dir":
            if i + 1 >= len(args):
                sys.stderr.write("--session-dir needs a folder\n")
                return 2
            os.environ[SESSION_DIR_ENV] = args[i + 1]
            i += 2
        elif arg.startswith("--session-dir="):
            os.environ[SESSION_DIR_ENV] = arg.partition("=")[2]
            i += 1
        else:
            rest.append(arg)
            i += 1
    from ptserver.server import main as server_main

    return server_main(rest)


if __name__ == "__main__":
    sys.exit(main())
