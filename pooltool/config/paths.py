import os
from pathlib import Path

HOME = Path.home()

# POOLTOOL_CONFIG_DIR lets one checkout keep its settings apart from every other
# pooltool on the machine: an older version finds the shared ~/.config/pooltool
# "malformed", moves the user's files aside and writes its own defaults.
# An empty value counts as unset: Path("") would be the current working directory.
CONFIG_DIR = Path(os.environ.get("POOLTOOL_CONFIG_DIR") or HOME / ".config/pooltool")
CONFIG_DIR.mkdir(parents=True, exist_ok=True)

PHYSICS_DIR = CONFIG_DIR / "physics"
PHYSICS_DIR.mkdir(exist_ok=True)

GENERAL_CONFIG = CONFIG_DIR / "general.yaml"
