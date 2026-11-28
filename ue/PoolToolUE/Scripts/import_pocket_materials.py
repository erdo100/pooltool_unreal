"""Make the contact shadow material of the balls (editor Python).

Owner: D4 (pocket drops and balls in the air). Run it with ``ue\\tools\\rebuild_assets.ps1``
or alone::

    ue\\tools\\editor_python.ps1 -Script ue\\PoolToolUE\\Scripts\\import_pocket_materials.py

``/Game/PoolTool/Materials/M_PtContactShadow``: a translucent, unlit, two-sided material for
the flat disc under every ball (``APtBallActor::ContactShadow``, an engine plane scaled to
the disc's diameter). The colour is black; the opacity is a soft round falloff,
``Strength * saturate(1 - 2 * distance(uv, (0.5, 0.5))) ^ Falloff``, so the disc is darkest
in its centre and has no edge. C++ sets ``Strength`` (0 to 1) from the ball's height
(``Private/Table/PtPocketShadow.cpp``). Running the script again replaces the asset.
"""

from __future__ import annotations

import unreal

FOLDER = "/Game/PoolTool/Materials"
NAME = "M_PtContactShadow"

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def expression(material, cls, x: int, y: int, **properties):
    node = mel.create_material_expression(material, cls, x, y)
    for key, value in properties.items():
        node.set_editor_property(key, value)
    return node


def link(source, target, target_input: str, source_output: str = "") -> None:
    if not mel.connect_material_expressions(
        source, source_output, target, target_input
    ):
        raise RuntimeError(
            f"cannot connect {source.get_name()}.{source_output} -> {target.get_name()}.{target_input}"
        )


def main() -> int:
    path = f"{FOLDER}/{NAME}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    material = tools.create_asset(
        NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew()
    )
    if material is None:
        raise RuntimeError(f"cannot create {path}")
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)

    coords = expression(material, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    centre = expression(
        material, unreal.MaterialExpressionConstant2Vector, -900, 160, r=0.5, g=0.5
    )
    distance = expression(material, unreal.MaterialExpressionDistance, -700, 0)
    link(coords, distance, "A")
    link(centre, distance, "B")
    doubled = expression(material, unreal.MaterialExpressionMultiply, -520, 0, const_b=2.0)
    link(distance, doubled, "A")
    inverse = expression(material, unreal.MaterialExpressionOneMinus, -360, 0)
    link(doubled, inverse, "")
    inside = expression(material, unreal.MaterialExpressionSaturate, -220, 0)
    link(inverse, inside, "")
    falloff = expression(
        material,
        unreal.MaterialExpressionScalarParameter,
        -400,
        140,
        parameter_name="Falloff",
        default_value=1.6,
    )
    soft = expression(material, unreal.MaterialExpressionPower, -80, 0)
    link(inside, soft, "Base")
    link(falloff, soft, "Exp")
    strength = expression(
        material,
        unreal.MaterialExpressionScalarParameter,
        -80,
        160,
        parameter_name="Strength",
        default_value=0.5,
    )
    opacity = expression(material, unreal.MaterialExpressionMultiply, 120, 0)
    link(soft, opacity, "A")
    link(strength, opacity, "B")
    if not mel.connect_material_property(
        opacity, "", unreal.MaterialProperty.MP_OPACITY
    ):
        raise RuntimeError("cannot connect the opacity")
    black = expression(
        material,
        unreal.MaterialExpressionConstant3Vector,
        120,
        -160,
        constant=unreal.LinearColor(0.0, 0.0, 0.0, 1.0),
    )
    if not mel.connect_material_property(
        black, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR
    ):
        raise RuntimeError("cannot connect the colour")
    mel.recompile_material(material)
    assets.save_loaded_asset(material)
    unreal.log(f"import_pocket_materials: {path}")
    return 0


main()
