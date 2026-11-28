"""Make the parent materials of the procedural carom table (editor Python).

Owner: C3 (tables and balls), refined by D2 (look). Run it with ``ue\\tools\\rebuild_assets.ps1``
or alone::

    ue\\tools\\editor_python.ps1 -Script ue\\PoolToolUE\\Scripts\\import_table_materials.py

The carom table (``APtTableActor``, built in C++ from ``FPtTableGeometry::Carom``) gives
every surface a dynamic instance of one of these materials and sets its parameters from
the style preset (``FPtCaromStyle``). Everything lands in ``/Game/PoolTool/Materials``:

``T_PtFabric``, ``T_PtWood``
    pooltool's cloth and wood textures (``pooltool/models/table/fabric_1k``, ``wood_1k``),
    used only for their light and dark variation.
``M_PtCloth``
    Cloth shading model (a soft sheen): ``BaseColor`` times the fabric's brightness
    variation, coarse (``DetailStrength``, ``DetailGain``, ``TextureScale``) and fine
    (``WeaveStrength``, ``WeaveGain``, ``WeaveScale``); ``Sheen`` and ``SheenWhite`` (the
    fuzz colour), ``ClothAmount``, ``Roughness``, ``Specular``. The table's UVs are in metres.
``M_PtWood``
    Clear coat shading model: ``BaseColor`` and ``GrainColor`` mixed by the wood texture's
    grain: ``mask = saturate((luminance - GrainPivot) * GrainContrast)``; a negative
    contrast picks the dark grain lines (the filled grain of a cerused finish). A broad
    second sample (``VariationScale``, ``VariationStrength``) varies the tone from board to
    board. ``ClearCoat`` and ``ClearCoatRoughness`` are the lacquer.
``M_PtPaint``
    ``BaseColor``, ``Roughness``, ``Metallic``, ``Specular``, ``ClearCoat``,
    ``ClearCoatRoughness``: paint, powder coat, plastic, rubber and metal.
``M_PtEmissive``
    ``BaseColor`` plus ``EmissiveColor`` times ``EmissiveStrength``: lamp diffusers, LED
    strips, displays.
``MI_PtFloor``, ``MI_PtWall``, ``MI_PtCeiling``
    Constant instances for the level's room (``Scripts/build_level.py``).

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


# Materials whose clear coat (or cloth) amount is an input: Python cannot reach the pins
# CustomData0 and CustomData1 of the material, but a Make Material Attributes node has them
# by name (ClearCoat, ClearCoatRoughness), so these materials are built from attributes.
ATTRIBUTE_PINS = {
    unreal.MaterialProperty.MP_BASE_COLOR: "BaseColor",
    unreal.MaterialProperty.MP_METALLIC: "Metallic",
    unreal.MaterialProperty.MP_SPECULAR: "Specular",
    unreal.MaterialProperty.MP_ROUGHNESS: "Roughness",
    unreal.MaterialProperty.MP_SUBSURFACE_COLOR: "SubsurfaceColor",
    "ClearCoat": "ClearCoat",
    "ClearCoatRoughness": "ClearCoatRoughness",
}
PINS: dict[str, dict] = {}


def output(source, prop, source_output: str = "") -> None:
    material = source.get_outer()
    if material.get_name() in ATTRIBUTE_MATERIALS:
        PINS.setdefault(material.get_name(), {})[ATTRIBUTE_PINS[prop]] = (
            source,
            source_output,
        )
        return
    if not mel.connect_material_property(source, source_output, prop):
        raise RuntimeError(f"cannot connect {source.get_name()} to {prop}")


ATTRIBUTE_MATERIALS = {"M_PtCloth", "M_PtWood", "M_PtPaint"}


def scaled_texture(
    material,
    name: str,
    texture,
    scale: float,
    x: int,
    y: int,
    scale_name: str = "TextureScale",
):
    """A texture parameter sampled at TexCoord * <scale_name>, and the luminance of its RGB"""
    coords = expression(
        material, unreal.MaterialExpressionTextureCoordinate, x - 600, y
    )
    scale_node = scalar(material, scale_name, scale, x - 600, y + 80)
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
    pins = PINS.pop(material.get_name(), None)
    if pins:
        material.set_editor_property("use_material_attributes", True)
        make = expression(
            material, unreal.MaterialExpressionMakeMaterialAttributes, 1000, 0
        )
        for pin_name, (source, source_output) in pins.items():
            link(source, make, pin_name, source_output)
        if not mel.connect_material_property(
            make, "", unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES
        ):
            raise RuntimeError(f"cannot connect the attributes of {material.get_name()}")
    mel.recompile_material(material)
    assets.save_loaded_asset(material)


def multiply(material, a, b, x: int, y: int):
    node = expression(material, unreal.MaterialExpressionMultiply, x, y)
    link(a, node, "A")
    link(b, node, "B")
    return node


def detail_factor(material, luminance, gain_name, gain, strength_name, strength, x, y):
    """lerp(1, luminance * gain, strength): brightness variation around 1"""
    gain_node = scalar(material, gain_name, gain, x - 400, y + 160)
    brightness = multiply(material, luminance, gain_node, x - 200, y)
    one = expression(material, unreal.MaterialExpressionConstant, x - 200, y + 160, r=1.0)
    strength_node = scalar(material, strength_name, strength, x - 200, y + 240)
    factor = expression(material, unreal.MaterialExpressionLinearInterpolate, x, y)
    link(one, factor, "A")
    link(brightness, factor, "B")
    link(strength_node, factor, "Alpha")
    return factor


def make_cloth(fabric) -> None:
    """Billiard cloth: a worsted wool, matt with a soft sheen at grazing angles and a fine weave.

    Cloth shading model: the fuzz layer (FuzzColor times ClothAmount) gives the sheen that
    brightens the cloth towards the rims of the pockets and cushions and when seen at a low
    angle, which is what real cloth does under a lamp. Two samples of the fabric texture:
    the coarse one (``Detail``, 6 per metre) is the visible unevenness of the nap, the fine
    one (``Weave``, 48 per metre, 2 cm) the weave seen close up.
    """
    material = new_material("M_PtCloth")
    material.set_editor_property(
        "shading_model", unreal.MaterialShadingModel.MSM_CLOTH
    )
    coarse = scaled_texture(material, "Detail", fabric, 6.0, -400, 0)
    coarse_factor = detail_factor(
        material, coarse, "DetailGain", 2.4, "DetailStrength", 0.30, 0, 0
    )
    fine = scaled_texture(material, "Weave", fabric, 48.0, -400, 700, "WeaveScale")
    fine_factor = detail_factor(
        material, fine, "WeaveGain", 2.4, "WeaveStrength", 0.22, 0, 700
    )
    factor = multiply(material, coarse_factor, fine_factor, 200, 300)
    base = vector(
        material, "BaseColor", unreal.LinearColor(0.012, 0.13, 0.48, 1.0), 200, -200
    )
    color = multiply(material, base, factor, 400, -100)
    output(color, unreal.MaterialProperty.MP_BASE_COLOR)
    # The fuzz: the base colour pulled a third towards white, scaled by Sheen.
    white = expression(
        material,
        unreal.MaterialExpressionConstant3Vector,
        200,
        -400,
        constant=unreal.LinearColor(1.0, 1.0, 1.0, 1.0),
    )
    tint = scalar(material, "SheenWhite", 0.35, 200, -300)
    pale = expression(material, unreal.MaterialExpressionLinearInterpolate, 400, -300)
    link(color, pale, "A")
    link(white, pale, "B")
    link(tint, pale, "Alpha")
    sheen = scalar(material, "Sheen", 0.7, 400, -400)
    fuzz = multiply(material, pale, sheen, 600, -300)
    output(fuzz, unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
    output(
        scalar(material, "ClothAmount", 0.6, 600, -200),
        "ClearCoat",
    )
    output(
        scalar(material, "Roughness", 0.88, 600, 100),
        unreal.MaterialProperty.MP_ROUGHNESS,
    )
    output(
        scalar(material, "Specular", 0.25, 600, 200),
        unreal.MaterialProperty.MP_SPECULAR,
    )
    finish(material)


def make_wood(wood) -> None:
    """Wood: base and grain colour mixed by the grain of the texture, under an optional coat.

    ``mask = saturate((luminance - GrainPivot) * GrainContrast)`` (negative contrast picks
    the dark lines: the filled grain of a cerused finish); a second, broad sample of the
    texture (``Variation``, 0.2 of the grain's scale) lets whole boards differ in tone so
    that the pattern does not repeat visibly. ``ClearCoat`` is the lacquer (0 for oiled or
    cerused wood), ``ClearCoatRoughness`` its gloss.
    """
    material = new_material("M_PtWood")
    material.set_editor_property(
        "shading_model", unreal.MaterialShadingModel.MSM_CLEAR_COAT
    )
    luminance = scaled_texture(material, "Grain", wood, 0.8, -400, 0)
    pivot = scalar(material, "GrainPivot", 0.3, -400, 160)
    contrast = scalar(material, "GrainContrast", 1.0, -400, 240)
    shifted = expression(material, unreal.MaterialExpressionSubtract, -200, 0)
    link(luminance, shifted, "A")
    link(pivot, shifted, "B")
    stretched = multiply(material, shifted, contrast, -50, 0)
    mask = expression(material, unreal.MaterialExpressionSaturate, 100, 0)
    link(stretched, mask, "")
    base = vector(
        material, "BaseColor", unreal.LinearColor(0.05, 0.025, 0.012, 1.0), 100, -250
    )
    grain = vector(
        material, "GrainColor", unreal.LinearColor(0.12, 0.06, 0.03, 1.0), 100, -150
    )
    mixed = expression(material, unreal.MaterialExpressionLinearInterpolate, 300, -100)
    link(base, mixed, "A")
    link(grain, mixed, "B")
    link(mask, mixed, "Alpha")
    broad = scaled_texture(
        material, "Variation", wood, 0.16, -400, 500, "VariationScale"
    )
    broad_factor = detail_factor(
        material, broad, "VariationGain", 2.2, "VariationStrength", 0.35, 0, 500
    )
    color = multiply(material, mixed, broad_factor, 500, -100)
    output(color, unreal.MaterialProperty.MP_BASE_COLOR)
    output(
        scalar(material, "Roughness", 0.45, 500, 100),
        unreal.MaterialProperty.MP_ROUGHNESS,
    )
    output(
        scalar(material, "Specular", 0.5, 500, 200), unreal.MaterialProperty.MP_SPECULAR
    )
    output(
        scalar(material, "ClearCoat", 0.0, 500, 300),
        "ClearCoat",
    )
    output(
        scalar(material, "ClearCoatRoughness", 0.15, 500, 400),
        "ClearCoatRoughness",
    )
    finish(material)


def make_paint() -> None:
    """Paint, powder coat, plastic, rubber, metal; ``ClearCoat`` for a lacquered finish"""
    material = new_material("M_PtPaint")
    material.set_editor_property(
        "shading_model", unreal.MaterialShadingModel.MSM_CLEAR_COAT
    )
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
    output(
        scalar(material, "ClearCoat", 0.0, 0, 450),
        "ClearCoat",
    )
    output(
        scalar(material, "ClearCoatRoughness", 0.15, 0, 550),
        "ClearCoatRoughness",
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


def make_instance(
    name: str, parent_name: str, vectors: dict, scalars: dict
) -> None:
    """A constant material instance of one of the parents, for the level's room"""
    path = f"{FOLDER}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    instance = tools.create_asset(
        name,
        FOLDER,
        unreal.MaterialInstanceConstant,
        unreal.MaterialInstanceConstantFactoryNew(),
    )
    if instance is None:
        raise RuntimeError(f"cannot create {path}")
    parent = unreal.load_asset(f"{FOLDER}/{parent_name}")
    mel.set_material_instance_parent(instance, parent)
    for key, value in vectors.items():
        mel.set_material_instance_vector_parameter_value(instance, key, value)
    for key, value in scalars.items():
        mel.set_material_instance_scalar_parameter_value(instance, key, value)
    mel.update_material_instance(instance)
    assets.save_loaded_asset(instance)


def srgb(r: int, g: int, b: int) -> unreal.LinearColor:
    def linear(c: int) -> float:
        c = c / 255.0
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4

    return unreal.LinearColor(linear(r), linear(g), linear(b), 1.0)


def make_room() -> None:
    """The level's floor, walls and ceiling (Scripts/build_level.py)"""
    # The floor plane is 30 m across with UVs 0..1, so the texture scale is per plane:
    # 30 m times 18 per metre.
    make_instance(
        "MI_PtFloor",
        "M_PtCloth",
        {"BaseColor": srgb(44, 42, 42)},
        {
            "TextureScale": 540.0,
            "WeaveScale": 2400.0,
            "DetailStrength": 0.6,
            "WeaveStrength": 0.4,
            "Roughness": 0.95,
            "Sheen": 0.2,
        },
    )
    make_instance(
        "MI_PtWall",
        "M_PtPaint",
        {"BaseColor": srgb(140, 130, 118)},
        {"Roughness": 0.92, "Specular": 0.2},
    )
    make_instance(
        "MI_PtCeiling",
        "M_PtPaint",
        {"BaseColor": srgb(176, 172, 166)},
        {"Roughness": 0.95, "Specular": 0.1},
    )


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
    make_room()
    unreal.log(
        f"import_table_materials: {sorted(assets.list_assets(FOLDER, recursive=False))}"
    )
    return 0


main()
