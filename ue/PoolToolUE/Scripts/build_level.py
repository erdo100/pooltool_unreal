"""Build the default level /Game/PoolTool/Maps/Main from scratch (editor Python).

Run it with ``ue\\tools\\rebuild_assets.ps1`` (all generated assets) or alone::

    ue\\tools\\editor_python.ps1 -Script ue\\PoolToolUE\\Scripts\\build_level.py

Generated assets rule: every .uasset/.umap under Content/ comes from a script like this
one, is not versioned, and is rebuilt after every merge; nobody edits one by hand.

What the level holds (world frame of ue_port/WAVE_C.md: pooltool's origin is the world
origin, the cloth at Z = 0, pooltool's x along Unreal's Y and y along X):

- ``PtTableAnchor`` (TargetPoint, tag PtTableAnchor) at the origin, where the table goes
  (C3 spawns the table there at runtime; the level holds no table).
- ``PtFloor`` (a 30 m plane, tag PtFloor) at Z = -70.8 cm: every pooltool table is 0.708 m
  high; C3 moves it when a table differs.
- ``PtLamp`` (rect light over the table at pooltool's lights_height, 1.99 m), ``PtFill``
  (dim directional light), ``PtSkyLight`` and ``PtExposure`` (unbound post process volume
  with fixed exposure): plain, even light that D2 refines. C3 moves ``PtLamp`` at runtime
  to the table's centre, just under its lamp mesh at the table's lights_height.
- No room mesh yet. One added later carries the actor tag ``PtRoom``: C7's "Room" setting
  hides the actors with that tag.
- ``PtDefaultCamera`` behind the head rail looking at the table centre.

The actors are placed in the outliner folder PoolTool. Running it again replaces the
level. Positions are for the carom table (2.84 m x 1.42 m); the cameras of C5 follow
the real table at runtime.
"""

from __future__ import annotations

import unreal

LEVEL = "/Game/PoolTool/Maps/Main"
TABLE_HEIGHT_CM = 70.8
LIGHTS_HEIGHT_CM = 199.0
# Centre of the carom table's playing surface: pooltool (w/2, l/2) = (0.71, 1.42) m.
TABLE_CENTRE = unreal.Vector(142.0, 71.0, 0.0)
FOLDER = "PoolTool"


def spawn(
    actor_class,
    label: str,
    location: unreal.Vector,
    rotation: unreal.Rotator | None = None,
):
    # spawn_actor_from_object (asset -> actor) needs the editor's actor factories, which a
    # commandlet lacks; spawning by class works in both modes.
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    rotation = rotation or unreal.Rotator(0.0, 0.0, 0.0)
    actor = actors.spawn_actor_from_class(actor_class, location, rotation)
    if actor is None:
        raise RuntimeError(f"could not spawn {label}")
    actor.set_actor_label(label)
    actor.set_folder_path(FOLDER)
    actor.set_editor_property("tags", [unreal.Name(label)])
    return actor


def build() -> int:
    assets = unreal.EditorAssetLibrary
    if assets.does_asset_exist(LEVEL) and not assets.delete_asset(LEVEL):
        raise RuntimeError(f"cannot delete the old {LEVEL}")
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    if world is None:
        raise RuntimeError("new_blank_map failed")

    spawn(unreal.TargetPoint, "PtTableAnchor", unreal.Vector(0.0, 0.0, 0.0))

    floor = spawn(
        unreal.StaticMeshActor,
        "PtFloor",
        unreal.Vector(TABLE_CENTRE.x, TABLE_CENTRE.y, -TABLE_HEIGHT_CM),
    )
    floor_mesh = floor.get_editor_property("static_mesh_component")
    floor_mesh.set_mobility(
        unreal.ComponentMobility.MOVABLE
    )  # C3 moves it to the table's height
    plane = unreal.load_asset("/Engine/BasicShapes/Plane.Plane")
    if plane is None or not floor_mesh.set_static_mesh(plane):
        raise RuntimeError("cannot give PtFloor the mesh /Engine/BasicShapes/Plane")
    floor.set_actor_scale3d(unreal.Vector(30.0, 30.0, 1.0))

    lamp = spawn(
        unreal.RectLight,
        "PtLamp",
        unreal.Vector(TABLE_CENTRE.x, TABLE_CENTRE.y, LIGHTS_HEIGHT_CM),
        unreal.Rotator(0.0, -90.0, 0.0),  # pitch -90: pointing down
    )
    lamp_light = lamp.get_component_by_class(unreal.RectLightComponent)
    lamp_light.set_editor_property("source_width", 200.0)
    lamp_light.set_editor_property("source_height", 60.0)
    lamp_light.set_editor_property("intensity", 40.0)
    lamp_light.set_editor_property("attenuation_radius", 1000.0)

    fill = spawn(
        unreal.DirectionalLight,
        "PtFill",
        unreal.Vector(0.0, 0.0, 400.0),
        unreal.Rotator(0.0, -55.0, 30.0),
    )
    fill.get_component_by_class(unreal.DirectionalLightComponent).set_editor_property(
        "intensity", 1.5
    )

    sky = spawn(unreal.SkyLight, "PtSkyLight", unreal.Vector(0.0, 0.0, 300.0))
    sky_light = sky.get_component_by_class(unreal.SkyLightComponent)
    sky_light.set_editor_property("intensity", 0.6)
    sky_light.set_editor_property("lower_hemisphere_is_black", False)

    exposure = spawn(
        unreal.PostProcessVolume, "PtExposure", unreal.Vector(0.0, 0.0, 0.0)
    )
    exposure.set_editor_property("unbound", True)
    settings = exposure.get_editor_property("settings")
    settings.set_editor_property("override_auto_exposure_method", True)
    settings.set_editor_property(
        "auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL
    )
    settings.set_editor_property("override_auto_exposure_bias", True)
    settings.set_editor_property("auto_exposure_bias", 10.0)
    exposure.set_editor_property("settings", settings)

    eye = unreal.Vector(-170.0, TABLE_CENTRE.y, 175.0)
    look = unreal.MathLibrary.find_look_at_rotation(eye, TABLE_CENTRE)
    spawn(unreal.CameraActor, "PtDefaultCamera", eye, look)

    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError(f"saving {LEVEL} failed")
    count = len(
        unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
    )
    unreal.log(f"build_level: saved {LEVEL} with {count} actors")
    return 0


build()
