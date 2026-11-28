"""Make the parent materials of the procedural carom table (editor Python).

Owner: C3 (tables and balls). Run it with ``ue\\tools\\rebuild_assets.ps1`` or alone::

    ue\\tools\\editor_python.ps1 -Script ue\\PoolToolUE\\Scripts\\import_table_materials.py

The carom table (``APtTableActor``, built in C++ from ``FPtTableGeometry::Carom``) gives
every surface a dynamic instance of one of these materials and sets its parameters from
the style preset (``FPtCaromStyle``). They are deliberately plain; D2 refines light and
materials later. Everything lands in ``/Game/PoolTool/Materials``:

``T_PtFabric``, ``T_PtWood``
    pooltool's cloth and wood textures (``pooltool/models/table/fabric_1k``, ``wood_1k``),
    used only for their light and dark variation.
``M_PtCloth``
    ``BaseColor`` times the fabric's brightness variation (``DetailStrength``,
    ``DetailGain``), ``Roughness``, ``Specular``; ``TextureScale`` repeats per metre (the
    table's UVs are in metres).
``M_PtWood``
    ``BaseColor`` and ``GrainColor`` mixed by the wood texture's grain:
    ``mask = saturate((luminance - GrainPivot) * GrainContrast)``; a negative contrast
    picks the dark grain lines (the filled grain of a cerused finish).
``M_PtPaint``
    ``BaseColor``, ``Roughness``, ``Metallic``, ``Specular``: paint, powder coat, plastic,
    rubber and metal.
``M_PtEmissive``
    ``BaseColor`` plus ``EmissiveColor`` times ``EmissiveStrength``: lamp diffusers, LED
    strips, displays.

The parameter names are read by ``Private/Table/PtTableMaterials.cpp``; change both
together. Running the script again replaces the assets.
"""

from __future__ import annotations

import unreal

FOLDER = "/Game/PoolTool/Materials"
LUMINANCE = unreal.LinearColor(0.2126, 0.7152, 0.0722, 0.0)

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def repository_root() -> str:
    return unreal.PtEditorLibrary.get_repository_root().replace("\\", "/").rstrip("/")


def import_texture(source: str, name: str) -> unreal.Texture2D:
    path = f"{FOLDER}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", source)
    task.set_editor_property("destination_path", FOLDER)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    tools.import_asset_tasks([task])
    texture = unreal.load_asset(path)
    if texture is None:
        raise RuntimeError(
            f"importing {source} as {path} failed: {list(task.get_editor_property('imported_object_paths'))}"
        )
    return texture


def new_material(name: str) -> unreal.Material:
    path = f"{FOLDER}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    material = tools.create_asset(
        name, FOLDER, unreal.Material, unreal.MaterialFactoryNew()
    )
    if material is None:
        raise RuntimeError(f"cannot create {path}")
    return material


def expression(material, cls, x: int, y: int, **properties):
    node = mel.create_material_expression(material, cls, x, y)
    for key, value in properties.items():
        node.set_editor_property(key, value)
    return node


def scalar(material, name: str, value: float, x: int, y: int):
    return expression(
        material,
        unreal.MaterialExpressionScalarParameter,
        x,
        y,
        parameter_name=name,
        default_value=value,
    )


def vector(material, name: str, value: unreal.LinearColor, x: int, y: int):
    return expression(
        material,
        unreal.MaterialExpressionVectorParameter,
        x,
        y,
        parameter_name=name,
        default_value=value,
    )


def link(source, target, target_input: str, source_output: str = "") -> None:
    if not mel.connect_material_expressions(
        source, source_output, target, target_input
    ):
        raise RuntimeError(
            f"cannot connect {source.get_name()}.{source_output} -> {target.get_name()}.{target_input}"
        )


def output(source, prop, source_output: str = "") -> None:
    if not mel.connect_material_property(source, source_output, prop):
        raise RuntimeError(f"cannot connect {source.get_name()} to {prop}")


def scaled_texture(material, name: str, texture, scale: float, x: int, y: int):
    """A texture parameter sampled at TexCoord * TextureScale, and the luminance of its RGB"""
    coords = expression(
        material, unreal.MaterialExpressionTextureCoordinate, x - 600, y
    )
    scale_node = scalar(material, "TextureScale", scale, x - 600, y + 80)
    uv = expression(material, unreal.MaterialExpressionMultiply, x - 400, y)
    link(coords, uv, "A")
    link(scale_node, uv, "B")
    sample = expression(
        material,
        unreal.MaterialExpressionTextureSampleParameter2D,
        x - 250,
        y,
        parameter_name=name,
        texture=texture,
    )
    link(uv, sample, "UVs")
    weights = expression(
        material,
        unreal.MaterialExpressionConstant3Vector,
        x - 250,
        y + 220,
        constant=LUMINANCE,
    )
    luminance = expression(material, unreal.MaterialExpressionDotProduct, x, y)
    link(sample, luminance, "A", "RGB")
    link(weights, luminance, "B")
    return luminance


def finish(material) -> None:
    mel.recompile_material(material)
    assets.save_loaded_asset(material)


def make_cloth(fabric) -> None:
    material = new_material("M_PtCloth")
    luminance = scaled_texture(material, "Detail", fabric, 6.0, -400, 0)
    gain = scalar(material, "DetailGain", 2.4, -400, 160)
    brightness = expression(material, unreal.MaterialExpressionMultiply, -200, 0)
    link(luminance, brightness, "A")
    link(gain, brightness, "B")
    one = expression(material, unreal.MaterialExpressionConstant, -200, 160, r=1.0)
    strength = scalar(material, "DetailStrength", 0.35, -200, 240)
    factor = expression(material, unreal.MaterialExpressionLinearInterpolate, 0, 0)
    link(one, factor, "A")
    link(brightness, factor, "B")
    link(strength, factor, "Alpha")
    base = vector(
        material, "BaseColor", unreal.LinearColor(0.012, 0.13, 0.48, 1.0), 0, -200
    )
    color = expression(material, unreal.MaterialExpressionMultiply, 200, -100)
    link(base, color, "A")
    link(factor, color, "B")
    output(color, unreal.MaterialProperty.MP_BASE_COLOR)
    output(
        scalar(material, "Roughness", 0.92, 200, 100),
        unreal.MaterialProperty.MP_ROUGHNESS,
    )
    output(
        scalar(material, "Specular", 0.2, 200, 200), unreal.MaterialProperty.MP_SPECULAR
    )
    finish(material)


def make_wood(wood) -> None:
    material = new_material("M_PtWood")
    luminance = scaled_texture(material, "Grain", wood, 0.8, -400, 0)
    pivot = scalar(material, "GrainPivot", 0.3, -400, 160)
    contrast = scalar(material, "GrainContrast", 1.0, -400, 240)
    shifted = expression(material, unreal.MaterialExpressionSubtract, -200, 0)
    link(luminance, shifted, "A")
    link(pivot, shifted, "B")
    stretched = expression(material, unreal.MaterialExpressionMultiply, -50, 0)
    link(shifted, stretched, "A")
    link(contrast, stretched, "B")
    mask = expression(material, unreal.MaterialExpressionSaturate, 100, 0)
    link(stretched, mask, "")
    base = vector(
        material, "BaseColor", unreal.LinearColor(0.05, 0.025, 0.012, 1.0), 100, -250
    )
    grain = vector(
        material, "GrainColor", unreal.LinearColor(0.12, 0.06, 0.03, 1.0), 100, -150
    )
    color = expression(material, unreal.MaterialExpressionLinearInterpolate, 300, -100)
    link(base, color, "A")
    link(grain, color, "B")
    link(mask, color, "Alpha")
    output(color, unreal.MaterialProperty.MP_BASE_COLOR)
    output(
        scalar(material, "Roughness", 0.45, 300, 100),
        unreal.MaterialProperty.MP_ROUGHNESS,
    )
    output(
        scalar(material, "Specular", 0.5, 300, 200), unreal.MaterialProperty.MP_SPECULAR
    )
    finish(material)


def make_paint() -> None:
    material = new_material("M_PtPaint")
    output(
        vector(material, "BaseColor", unreal.LinearColor(0.02, 0.02, 0.02, 1.0), 0, 0),
        unreal.MaterialProperty.MP_BASE_COLOR,
    )
    output(
        scalar(material, "Roughness", 0.5, 0, 150), unreal.MaterialProperty.MP_ROUGHNESS
    )
    output(
        scalar(material, "Metallic", 0.0, 0, 250), unreal.MaterialProperty.MP_METALLIC
    )
    output(
        scalar(material, "Specular", 0.5, 0, 350), unreal.MaterialProperty.MP_SPECULAR
    )
    finish(material)


def make_emissive() -> None:
    material = new_material("M_PtEmissive")
    output(
        vector(material, "BaseColor", unreal.LinearColor(0.02, 0.02, 0.02, 1.0), 0, 0),
        unreal.MaterialProperty.MP_BASE_COLOR,
    )
    color = vector(
        material, "EmissiveColor", unreal.LinearColor(1.0, 0.85, 0.65, 1.0), -200, 150
    )
    strength = scalar(material, "EmissiveStrength", 5.0, -200, 300)
    emissive = expression(material, unreal.MaterialExpressionMultiply, 0, 150)
    link(color, emissive, "A")
    link(strength, emissive, "B")
    output(emissive, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    output(
        scalar(material, "Roughness", 0.6, 0, 400), unreal.MaterialProperty.MP_ROUGHNESS
    )
    finish(material)


def main() -> int:
    repo = repository_root()
    fabric = import_texture(
        f"{repo}/pooltool/models/table/fabric_1k/Fabric059_1K_Color.jpg", "T_PtFabric"
    )
    wood = import_texture(
        f"{repo}/pooltool/models/table/wood_1k/Wood048_1K_Color.jpg", "T_PtWood"
    )
    make_cloth(fabric)
    make_wood(wood)
    make_paint()
    make_emissive()
    unreal.log(
        f"import_table_materials: {sorted(assets.list_assets(FOLDER, recursive=False))}"
    )
    return 0


main()
