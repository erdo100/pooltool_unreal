"""Refine the look of the imported ball, cue and table models (editor Python).

Owner: D2 (look and performance). Run it with ``ue\\tools\\rebuild_assets.ps1`` (it runs
after every ``import_*`` script, which is the point: it changes what they imported) or
alone::

    ue\\tools\\editor_python.ps1 -Script ue\\PoolToolUE\\Scripts\\build_look_materials.py

The models come with Interchange's glTF material instances (``MI_Default_Opaque`` and its
double-sided twin). Every one is given a better parent with the same parameters, and the
parameters of the new layer:

- balls (``/Game/PoolTool/Balls``): ``MI_ClearCoat_Opaque``, ``ClearCoatFactor`` 1 with a
  very smooth coat over a satin base, the glossy phenolic resin of a real ball;
- the cue (``/Game/PoolTool/Cue``): the same with a weaker, rougher coat, a satin varnish
  (the tip and the rubber stay as imported: their materials are named after them);
- pool and snooker tables (``/Game/PoolTool/Tables``): the cloth gets ``MI_Sheen_Opaque``
  (a faint sheen, rough), the wood a satin clear coat.

Running it again changes nothing that was changed (a parent that is already the new one is
kept). A glTF re-import (``import_balls_models.py`` and the others) starts from the
engine's parents again, so this script always runs after them.
"""

from __future__ import annotations

import unreal

assets = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
GLTF = "/InterchangeAssets/gltf/MaterialInstances"


def instances(root: str):
    for path in sorted(assets.list_assets(root, recursive=True)):
        if "/Materials/" not in path:
            continue
        asset = unreal.load_asset(path)
        if isinstance(asset, unreal.MaterialInstanceConstant):
            yield path, asset


def reparent(instance, family: str) -> bool:
    """Give the instance the same parent of another family ("ClearCoat", "Sheen")"""
    parent = instance.get_editor_property("parent")
    name = parent.get_name()
    if name.startswith(f"MI_{family}_"):
        return True
    if not name.startswith("MI_Default_"):
        return False  # blend, mask, unlit: not ours to change
    wanted = unreal.load_asset(f"{GLTF}/MI_{family}_{name[len('MI_Default_'):]}")
    if wanted is None:
        return False
    mel.set_material_instance_parent(instance, wanted)
    return True


def finish(instance) -> None:
    mel.update_material_instance(instance)
    assets.save_loaded_asset(instance)


def scalar(instance, name: str, value: float) -> None:
    mel.set_material_instance_scalar_parameter_value(instance, name, value)


def vector(instance, name: str, value: unreal.LinearColor) -> None:
    mel.set_material_instance_vector_parameter_value(instance, name, value)


def coat(root: str, label: str, factor: float, coat_roughness: float, roughness, skip=()):
    changed = 0
    for path, instance in instances(root):
        if any(word in path.lower() for word in skip):
            continue
        if not reparent(instance, "ClearCoat"):
            continue
        scalar(instance, "ClearCoatFactor", factor)
        scalar(instance, "ClearCoatRoughnessFactor", coat_roughness)
        if roughness is not None:
            scalar(instance, "RoughnessFactor", roughness)
        finish(instance)
        changed += 1
    unreal.log(f"build_look_materials: {label}: {changed} material(s) with a clear coat")


def main() -> int:
    coat("/Game/PoolTool/Balls", "balls", 1.0, 0.03, 0.32)
    coat("/Game/PoolTool/Cue", "cue", 0.6, 0.2, 0.5, skip=("tip", "rubber", "bumper"))
    cloths = woods = 0
    for path, instance in instances("/Game/PoolTool/Tables"):
        name = path.lower()
        if "cloth" in name:
            if reparent(instance, "Sheen"):
                vector(instance, "SheenColorFactor", unreal.LinearColor(0.35, 0.37, 0.4, 1.0))
                scalar(instance, "SheenRoughnessFactor", 0.55)
                finish(instance)
                cloths += 1
        elif "wood" in name:
            if reparent(instance, "ClearCoat"):
                scalar(instance, "ClearCoatFactor", 0.35)
                scalar(instance, "ClearCoatRoughnessFactor", 0.25)
                finish(instance)
                woods += 1
    unreal.log(f"build_look_materials: tables: {cloths} cloth(s) with a sheen, {woods} wood(s) with a coat")
    return 0


main()
