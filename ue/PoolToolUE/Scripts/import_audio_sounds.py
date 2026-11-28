"""Import the game's synthesised sounds into /Game/PoolTool/Audio (editor Python, D3).

Run it with ``ue\\tools\\rebuild_assets.ps1`` (all generated assets) or alone::

    ue\\tools\\rebuild_assets.ps1 -Only import_audio_sounds

The WAV files are made by ``Scripts/audio/synth_sounds.py`` with numpy, which the editor's
own Python lacks: this script starts the project's venv Python for it (``POOLTOOL_PYTHON``,
else the ``.venv`` of the checkout, else of the main checkout when this is a worktree) and
writes them to ``Saved/Audio`` (ignored by git). Each file becomes ``SW_<name>``; ``RollLoop``
loops. ``UPtAudioSubsystem`` loads them by these paths and plays nothing when one is missing.

Running it again replaces the assets.
"""

from __future__ import annotations

import os
import subprocess

import unreal

DEST = "/Game/PoolTool/Audio"
SOUNDS = ["BallBall", "Cushion", "CueStrike", "PocketDrop", "PocketBottom", "ClothLand", "RollLoop"]
LOOPING = {"RollLoop"}


def log(message: str) -> None:
    unreal.log(f"[import_audio_sounds] {message}")


def find_python(root: str) -> str:
    candidates = [os.environ.get("POOLTOOL_PYTHON", ""), os.path.join(root, ".venv", "Scripts", "python.exe")]
    git_file = os.path.join(root, ".git")
    if os.path.isfile(git_file):  # a worktree: "gitdir: <main>/.git/worktrees/<name>"
        with open(git_file, encoding="utf-8") as f:
            text = f.read().strip()
        if text.startswith("gitdir:"):
            git_dir = os.path.normpath(text[len("gitdir:") :].strip())
            main_root = os.path.dirname(os.path.dirname(os.path.dirname(git_dir)))
            candidates.append(os.path.join(main_root, ".venv", "Scripts", "python.exe"))
    for candidate in candidates:
        if candidate and os.path.isfile(candidate):
            return candidate
    raise RuntimeError("no venv Python for synth_sounds.py (set POOLTOOL_PYTHON); looked at " + ", ".join(candidates))


def synthesise(root: str) -> str:
    out_dir = os.path.join(root, "ue", "PoolToolUE", "Saved", "Audio")
    script = os.path.join(root, "ue", "PoolToolUE", "Scripts", "audio", "synth_sounds.py")
    env = dict(os.environ, PYTHONNOUSERSITE="1")
    result = subprocess.run(
        [find_python(root), script, "--out", out_dir], env=env, capture_output=True, text=True, cwd=root, check=False
    )
    log(result.stdout.strip())
    if result.returncode != 0:
        raise RuntimeError("synth_sounds.py failed: " + result.stderr.strip())
    return out_dir


def import_sound(name: str, wav: str) -> bool:
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", wav)
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("destination_name", f"SW_{name}")
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("replace_existing_settings", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    path = f"{DEST}/SW_{name}"
    asset = unreal.EditorAssetLibrary.load_asset(path)
    if not isinstance(asset, unreal.SoundWave):
        log(f"{path}: not a sound wave after the import ({asset})")
        return False
    asset.set_editor_property("looping", name in LOOPING)
    unreal.EditorAssetLibrary.save_loaded_asset(asset)
    log(f"{path}: {asset.get_editor_property('duration'):.3f} s, looping {name in LOOPING}")
    return True


def build() -> int:
    root = unreal.PtEditorLibrary.get_repository_root()
    wav_dir = synthesise(root)
    failed = [name for name in SOUNDS if not import_sound(name, os.path.join(wav_dir, f"{name}.wav"))]
    if failed:
        log("failed: " + ", ".join(failed))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(build())
