"""Import pooltool's pool and snooker table models through Interchange (editor Python).

Owner: C3 (tables and balls). Run it with ``ue\\tools\\rebuild_assets.ps1`` (all generated
assets) or alone::

    ue\\tools\\editor_python.ps1 -Script ue\\PoolToolUE\\Scripts\\import_table_models.py

For every model folder ``pooltool/models/table/<model>/`` with a ``<model>.glb`` (the
``_pbr`` variant when there is one, as pooltool uses with physically based rendering):

1. A copy of the glTF file without the nodes drawn only with the material ``shadow`` goes
   to ``Saved/PoolTool/import/``: those are pooltool's painted cushion shadows, a stand-in
   for real shadows that Unreal casts itself (they would darken the cloth twice).
2. Interchange imports the copy into ``/Game/PoolTool/Tables/<model>/`` with the glTF
   pipelines of the project, all meshes combined into one static mesh, turned into the
   world frame of WAVE_C.md (a yaw of 90 degrees, see ``pipeline_stack``); no Nanite, no
   collision, no lightmap UVs: the table is drawn with dynamic light and the cue's
   collision is computed by C4, not by physics.
3. The static mesh is renamed ``SM_<model>``; ``APtTableActor`` loads it from there.
4. Its bounds are checked against the table's ``box`` in ``ue/fixtures/protocol/
   mock_game.json`` (the server's TableGeometry, measured by A5 from the same file),
   converted with CONTRACT.md 4.4. A mismatch fails the script. Together with the test
   ``PoolToolUE.Table.ModelPockets`` (pockets of the glTF files against pooltool's specs
   in the same frame) this pins the imported pockets to ``FPtTableGeometry::Pockets``.

All files go through one ``import_asset_tasks`` call: ``InterchangeManager.import_asset``
imports only the first file of a session in a commandlet (measured: every later call
returned an empty list and wrote nothing). Running the script again deletes and
reimports everything in those folders.
"""

from __future__ import annotations

import json
import os
import struct

import unreal

TABLES_ROOT = "/Game/PoolTool/Tables"
GLTF_ASSETS_PIPELINE = "/Interchange/Pipelines/DefaultGLTFAssetsPipeline"
GLTF_PIPELINE = "/Interchange/Pipelines/DefaultGLTFPipeline"
DROP_MATERIALS = {"shadow"}
TOLERANCE_CM = 0.05

assets = unreal.EditorAssetLibrary


def repository_root() -> str:
    return unreal.PtEditorLibrary.get_repository_root().replace("\\", "/").rstrip("/")


def project_dir() -> str:
    return unreal.Paths.convert_relative_path_to_full(
        unreal.Paths.project_dir()
    ).rstrip("/")


def model_sources(repo: str) -> dict[str, str]:
    """Model name to the glTF file to import"""
    table_dir = f"{repo}/pooltool/models/table"
    sources: dict[str, str] = {}
    for name in sorted(os.listdir(table_dir)):
        if name == "null":
            continue  # the bare plane of the procedural carom tables
        plain = f"{table_dir}/{name}/{name}.glb"
        pbr = f"{table_dir}/{name}/{name}_pbr.glb"
        if os.path.isfile(pbr):
            sources[name] = pbr
        elif os.path.isfile(plain):
            sources[name] = plain
    return sources


def read_glb(path: str) -> tuple[dict, bytes]:
    with open(path, "rb") as handle:
        data = handle.read()
    magic, _version, _length = struct.unpack_from("<III", data, 0)
    if magic != 0x46546C67:
        raise RuntimeError(f"{path} is not a binary glTF file")
    document: dict = {}
    binary = b""
    offset = 12
    while offset < len(data):
        length, kind = struct.unpack_from("<II", data, offset)
        chunk = data[offset + 8 : offset + 8 + length]
        if kind == 0x4E4F534A:
            document = json.loads(chunk)
        elif kind == 0x004E4942:
            binary = chunk
        offset += 8 + length
    return document, binary


def write_glb(path: str, document: dict, binary: bytes) -> None:
    text = json.dumps(document, separators=(",", ":")).encode("utf-8")
    text += b" " * ((4 - len(text) % 4) % 4)
    binary += b"\0" * ((4 - len(binary) % 4) % 4)
    chunks = struct.pack("<II", len(text), 0x4E4F534A) + text
    if binary:
        chunks += struct.pack("<II", len(binary), 0x004E4942) + binary
    header = struct.pack("<III", 0x46546C67, 2, 12 + len(chunks))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as handle:
        handle.write(header + chunks)


def without_shadow_nodes(source: str, target: str) -> list[str]:
    """Copy source to target without the scene nodes drawn only with DROP_MATERIALS"""
    document, binary = read_glb(source)
    materials = document.get("materials", [])

    def only_dropped(node_index: int) -> bool:
        node = document["nodes"][node_index]
        if "mesh" not in node or node.get("children"):
            return False
        primitives = document["meshes"][node["mesh"]]["primitives"]
        names = {
            materials[p["material"]].get("name", "") if "material" in p else ""
            for p in primitives
        }
        return bool(names) and names <= DROP_MATERIALS

    dropped: list[str] = []
    for scene in document.get("scenes", []):
        kept = []
        for index in scene.get("nodes", []):
            if only_dropped(index):
                dropped.append(document["nodes"][index].get("name", str(index)))
            else:
                kept.append(index)
        scene["nodes"] = kept
    write_glb(target, document, binary)
    return dropped


def pipeline_stack() -> unreal.InterchangePipelineStackOverride:
    """The project's glTF pipeline stack, set up for one combined static mesh

    The pipeline assets are changed in memory only (never saved); Interchange copies
    them for the import.
    """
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
    # Interchange maps glTF (x, y, z) metres to Unreal (x, z, y) centimetres (measured on
    # this engine: bounds X = 100 x_gltf, Y = 100 z_gltf, Z = 100 y_gltf). With pooltool's
    # glTF axes (x, -z, y) that is Unreal (x, -y, z) in pooltool terms; CONTRACT.md 4.4 wants
    # (y, x, z). The two differ by a yaw of +90 degrees, which the import bakes in.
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


def expected_bounds(repo: str) -> dict[str, tuple[list[float], list[float]]]:
    """Per model, the box of the server's TableGeometry in Unreal centimetres (X, Y, top)"""
    with open(
        f"{repo}/ue/fixtures/protocol/mock_game.json", encoding="utf-8"
    ) as handle:
        welcome = json.load(handle)["welcome"]
    result = {}
    for geometry in welcome["table_geometries"].values():
        model = geometry.get("model")
        if model is None:
            continue
        box = geometry["box"]
        # CONTRACT.md 4.4: Unreal.X = 100 y, Unreal.Y = 100 x, Unreal.Z = 100 z.
        result[model] = (
            [100 * box["y_min"], 100 * box["x_min"]],
            [100 * box["y_max"], 100 * box["x_max"], 100 * box["top"]],
        )
    return result


def finish_model(model: str, expected) -> None:
    folder = f"{TABLES_ROOT}/{model}"
    meshes = static_meshes_in(folder)
    if len(meshes) != 1:
        raise RuntimeError(f"{model}: expected one combined static mesh, got {meshes}")
    target = f"{folder}/SM_{model}"
    if meshes[0] != target and not assets.rename_asset(meshes[0], target):
        raise RuntimeError(f"{model}: cannot rename {meshes[0]} to {target}")
    mesh = unreal.load_asset(target)
    box = mesh.get_bounding_box()
    low, high = box.min, box.max
    slots = [
        str(m.material_slot_name) for m in mesh.get_editor_property("static_materials")
    ]
    unreal.log(
        f"import_table_models: {target} bounds X {low.x:.3f}..{high.x:.3f} Y {low.y:.3f}..{high.y:.3f} "
        f"Z {low.z:.3f}..{high.z:.3f} cm, {mesh.get_num_vertices(0)} vertices, slots {slots}"
    )
    if model in expected:
        want_low, want_high = expected[model]
        got = [low.x, low.y, high.x, high.y, high.z]
        want = want_low + want_high
        error = max(abs(a - b) for a, b in zip(got, want))
        if error > TOLERANCE_CM:
            raise RuntimeError(
                f"{model}: bounds {got} differ from the server's box {want} "
                f"(CONTRACT.md 4.4) by up to {error:.3f} cm"
            )
        unreal.log(
            f"import_table_models: {model} bounds match the server's box within {error:.4f} cm"
        )
    else:
        unreal.log_warning(
            f"import_table_models: {model} has no TableGeometry to check against"
        )
    assets.save_directory(folder)


def main() -> int:
    repo = repository_root()
    expected = expected_bounds(repo)
    sources = model_sources(repo)
    if not sources:
        raise RuntimeError(f"no table models under {repo}/pooltool/models/table")
    stack = pipeline_stack()
    tasks = []
    for model, source in sources.items():
        folder = f"{TABLES_ROOT}/{model}"
        if assets.does_directory_exist(folder):
            assets.delete_directory(folder)
        # The copy is named <model>.glb, so Interchange puts its assets under <folder>.
        filtered = f"{project_dir()}/Saved/PoolTool/import/{model}.glb"
        dropped = without_shadow_nodes(source, filtered)
        unreal.log(
            f"import_table_models: {model} from {os.path.basename(source)}, without {dropped}"
        )
        tasks.append(import_task(filtered, TABLES_ROOT, stack))
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for model in sources:
        finish_model(model, expected)
    unreal.log(f"import_table_models: imported {sorted(sources)}")
    return 0


main()
