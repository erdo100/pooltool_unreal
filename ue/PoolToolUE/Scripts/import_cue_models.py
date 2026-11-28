"""Import pooltool's cue models into /Game/PoolTool/Cue (editor Python, C4).

Run it with ``ue\\tools\\rebuild_assets.ps1`` (all generated assets) or alone::

    ue\\tools\\rebuild_assets.ps1 -Only import_cue_models

pooltool's models are ``pooltool/models/cue/<name>/cue.glb``. Each one becomes one static
one static mesh per part: ``Pool/cue/StaticMeshes/cue`` (the pool and carom cue, one
mesh) and ``Snooker/cue/StaticMeshes/cue_<part>`` (five parts in one frame), with materials
and textures beside them. Interchange scales to centimetres and keeps glTF's x axis: the
cue lies along +X with the tip at the origin, as ``APtCueActor`` expects (its ``PtCueModel``
lists the paths). The script logs the bounds of each imported mesh.

Running it again replaces the assets.
"""

from __future__ import annotations

import os

import unreal

DEST = "/Game/PoolTool/Cue"
MODELS = {  # destination folder: pooltool model
    "Pool": "cue",
    "Snooker": "cue_snooker",
}


def log(message: str) -> None:
    unreal.log(f"[import_cue_models] {message}")


def import_one(mesh_name: str, folder: str, glb: str) -> list[str]:
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", glb)
    task.set_editor_property("destination_path", f"{DEST}/{mesh_name}")
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("replace_existing_settings", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    paths = [str(p) for p in task.get_editor_property("imported_object_paths")]
    log(f"{folder}: imported {paths}")
    return paths


def build() -> int:
    root = unreal.PtEditorLibrary.get_repository_root()
    for mesh_name, folder in MODELS.items():
        glb = os.path.join(root, "pooltool", "models", "cue", folder, "cue.glb")
        if not os.path.isfile(glb):
            log(f"missing {glb}")
            return 1
        paths = import_one(mesh_name, folder, glb)
        meshes = []
        for path in paths:
            asset = unreal.EditorAssetLibrary.load_asset(path)
            if isinstance(asset, unreal.StaticMesh):
                meshes.append((path, asset))
            else:
                log(f"  {path}: {type(asset).__name__}")
        if not meshes:
            log(f"{folder}: no static mesh was imported")
            return 1
        for path, mesh in meshes:
            box = mesh.get_bounds()
            log(
                f"  {path}: origin {box.origin}, extent {box.box_extent}"
            )
    return 0


if __name__ == "__main__":
    raise SystemExit(build())
