"""Import every pooltool ball set through Interchange (editor Python).

Owner: C3 (tables and balls). Run it with ``ue\\tools\\rebuild_assets.ps1`` (all generated
assets) or alone::

    ue\\tools\\editor_python.ps1 -Script ue\\PoolToolUE\\Scripts\\import_balls_models.py

For every set ``pooltool/models/balls/<set>/``: each ``<id>.glb`` but ``shadow.glb``
(pooltool's painted shadow; Unreal casts real ones) becomes the static mesh
``/Game/PoolTool/Balls/<set>/SM_<id>`` with its material and texture under
``/Game/PoolTool/Balls/<set>/<id>/``, turned into the world frame like the tables (a yaw
of 90 degrees, see import_table_models.py). Then ``/Game/PoolTool/Balls/<set>/DA_<set>``
(``UPtBallSetData``) maps every ball id to its mesh: the files' ids and the ids of the
set's ``conversion.json`` (generic_snooker's red_01 .. red_15 draw ``red``), exactly
pooltool's ``BallSet.ball_path``. ``APtBallActor`` scales each model to the ball's radius
as pooltool does (``BallRender.get_scale_factor``: the x extent is the diameter).

The imported models are checked: one static mesh per file, centred on the origin within
0.01 cm, with equal extents on all three axes (a sphere). Running the script again
deletes and reimports everything under ``/Game/PoolTool/Balls``.
"""

from __future__ import annotations

import json
import os

import unreal

BALLS_ROOT = "/Game/PoolTool/Balls"
GLTF_ASSETS_PIPELINE = "/Interchange/Pipelines/DefaultGLTFAssetsPipeline"
GLTF_PIPELINE = "/Interchange/Pipelines/DefaultGLTFPipeline"
SKIP = {"shadow"}
TOLERANCE_CM = 0.01

assets = unreal.EditorAssetLibrary


def repository_root() -> str:
    return unreal.PtEditorLibrary.get_repository_root().replace("\\", "/").rstrip("/")


def ball_sets(repo: str) -> dict[str, dict[str, str]]:
    """Set name to {model id: glTF file}"""
    root = f"{repo}/pooltool/models/balls"
    sets: dict[str, dict[str, str]] = {}
    for name in sorted(os.listdir(root)):
        folder = f"{root}/{name}"
        if not os.path.isdir(folder):
            continue
        models = {
            os.path.splitext(file)[0]: f"{folder}/{file}"
            for file in sorted(os.listdir(folder))
            if file.endswith(".glb") and os.path.splitext(file)[0] not in SKIP
        }
        if models:
            sets[name] = models
    return sets


def conversion(repo: str, set_name: str) -> dict[str, str]:
    path = f"{repo}/pooltool/models/balls/{set_name}/conversion.json"
    if not os.path.isfile(path):
        return {}
    with open(path, encoding="utf-8") as handle:
        return {str(key): str(value) for key, value in json.load(handle).items()}


def pipeline_stack() -> unreal.InterchangePipelineStackOverride:
    """The project's glTF stack: one static mesh per file, turned by a yaw of 90 degrees"""
    assets_pipeline = unreal.load_asset(GLTF_ASSETS_PIPELINE)
    gltf_pipeline = unreal.load_asset(GLTF_PIPELINE)
    if assets_pipeline is None or gltf_pipeline is None:
        raise RuntimeError("the Interchange glTF pipelines are missing")
    mesh = assets_pipeline.get_editor_property("mesh_pipeline")
    mesh.set_editor_property(
        "combine_static_meshes_behavior",
        unreal.InterchangeCombineStaticMeshesBehavior.ALL,
    )
    mesh.set_editor_property("build_nanite", False)
    mesh.set_editor_property("collision", False)
    mesh.set_editor_property("generate_lightmap_u_vs", False)
    assets_pipeline.set_editor_property("import_offset_uniform_scale", 1.0)
    assets_pipeline.set_editor_property(
        "import_offset_rotation", unreal.Rotator(roll=0.0, pitch=0.0, yaw=90.0)
    )
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(assets_pipeline)
    stack.add_pipeline(gltf_pipeline)
    return stack


def import_task(source: str, destination: str, stack) -> unreal.AssetImportTask:
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", source)
    task.set_editor_property("destination_path", destination)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    task.set_editor_property("options", stack)
    return task


def static_meshes_in(folder: str) -> list[str]:
    found = []
    for path in assets.list_assets(folder, recursive=True):
        data = assets.find_asset_data(path)
        if str(data.asset_class_path.asset_name) == "StaticMesh":
            found.append(str(data.package_name))
    return found


def finish_ball(set_name: str, model_id: str) -> unreal.StaticMesh:
    folder = f"{BALLS_ROOT}/{set_name}/{model_id}"
    meshes = static_meshes_in(folder)
    if len(meshes) != 1:
        raise RuntimeError(
            f"{set_name}/{model_id}: expected one static mesh, got {meshes}"
        )
    target = f"{BALLS_ROOT}/{set_name}/SM_{model_id}"
    if not assets.rename_asset(meshes[0], target):
        raise RuntimeError(
            f"{set_name}/{model_id}: cannot rename {meshes[0]} to {target}"
        )
    mesh = unreal.load_asset(target)
    box = mesh.get_bounding_box()
    extent = [
        (box.max.x - box.min.x) / 2,
        (box.max.y - box.min.y) / 2,
        (box.max.z - box.min.z) / 2,
    ]
    centre = [
        (box.max.x + box.min.x) / 2,
        (box.max.y + box.min.y) / 2,
        (box.max.z + box.min.z) / 2,
    ]
    if (
        max(abs(c) for c in centre) > TOLERANCE_CM
        or max(extent) - min(extent) > TOLERANCE_CM
    ):
        raise RuntimeError(
            f"{target}: not a sphere at the origin: centre {centre}, half extents {extent}"
        )
    return mesh


def make_set_asset(
    set_name: str, meshes: dict[str, unreal.StaticMesh], converted: dict[str, str]
) -> None:
    name = f"DA_{set_name}"
    folder = f"{BALLS_ROOT}/{set_name}"
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.PtBallSetData)
    data = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.PtBallSetData, factory
    )
    if data is None:
        raise RuntimeError(f"cannot create {folder}/{name}")
    models = dict(meshes)
    for ball_id, model_id in converted.items():
        if model_id not in meshes:
            raise RuntimeError(
                f"{set_name}: conversion.json maps {ball_id} to the missing model {model_id}"
            )
        models.setdefault(ball_id, meshes[model_id])
    data.set_editor_property("set_name", set_name)
    data.set_editor_property("models", models)
    assets.save_loaded_asset(data)
    unreal.log(
        f"import_balls_models: {folder}/{name}: {len(models)} ids, {len(meshes)} models"
    )


def main() -> int:
    repo = repository_root()
    sets = ball_sets(repo)
    if not sets:
        raise RuntimeError(f"no ball sets under {repo}/pooltool/models/balls")
    if assets.does_directory_exist(BALLS_ROOT):
        assets.delete_directory(BALLS_ROOT)
    stack = pipeline_stack()
    tasks = [
        import_task(source, f"{BALLS_ROOT}/{set_name}", stack)
        for set_name, models in sets.items()
        for source in models.values()
    ]
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for set_name, models in sets.items():
        meshes = {model_id: finish_ball(set_name, model_id) for model_id in models}
        make_set_asset(set_name, meshes, conversion(repo, set_name))
        assets.save_directory(f"{BALLS_ROOT}/{set_name}")
    radius = {
        set_name: round(
            unreal.load_asset(f"{BALLS_ROOT}/{set_name}/SM_{next(iter(models))}")
            .get_bounding_box()
            .max.x,
            4,
        )
        for set_name, models in sets.items()
    }
    unreal.log(
        f"import_balls_models: imported {sum(len(m) for m in sets.values())} balls of {sorted(sets)}; model radius cm {radius}"
    )
    return 0


main()
