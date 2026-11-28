"""Where pooltool's packaged files (3D models, logos) live on disk.

These paths need no Panda3D, so code that only has to know where a model is, such as
the ball sets and table specs, can use them without loading the interface.
"""

from pathlib import Path

model_dir: Path = Path(__file__).parent / "models"
logo_dir: Path = Path(__file__).parent / "logo"
