"""``python -m ptserver``: run the game server (see ``ue_port/CONTRACT.md``)."""

import sys

from ptserver.server import main

if __name__ == "__main__":
    sys.exit(main())
