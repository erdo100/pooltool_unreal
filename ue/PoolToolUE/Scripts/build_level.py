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
- ``PtLamp`` (rect light, 9000 lm, 4300 K, 2.4 m x 1.1 m, over the table at pooltool's
  lights_height, 1.99 m): the main light, like the lamp over a match table. C3 moves it at
  runtime to the table's centre, just under its lamp mesh at the table's lights_height.
- ``PtFill`` (a big weak rect light from the side), ``PtSkyLight`` (a little ambient) and
  ``PtExposure`` (unbound post process volume: manual exposure EV100 8.3 for the lamp's
  700 lux, a little bloom and vignette, Lumen quality): D2's look. Light units are physical
  (lumens, kelvin); the constants at the top say what they are set against.
- The room (D2): ``PtWallFar``, ``PtWallNear``, ``PtWallLeft``, ``PtWallRight`` and
  ``PtCeiling`` (solid walls, a ceiling plane the top view sees through), all with the actor tag ``PtRoom``:
  C7's "Room" setting hides the actors with that tag. ``PtFloor`` is a carpet.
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

# Light in physical units: lumens and kelvin. The lamp is 9000 lm from a 2.4 m x 1.1 m panel
# two metres over the cloth, about the light of a lamp over a match table. EXPOSURE_EV100 is
# the manual exposure, found by eye against that lamp (the cloth reads as a mid-bright blue,
# the room as dim: a 700 lux table is middle grey at EV100 8.3 by the usual rule). Every
# light of the level and every emissive material (lamp glow, display) is set against it; the
# fill is 40000 lm because a big panel sends most of its light elsewhere than at the table.
LAMP_LUMENS = 9000.0
LAMP_KELVIN = 4300.0
LAMP_WIDTH_CM = 110.0  # across the table (world Y)
LAMP_LENGTH_CM = 240.0  # along the table (world X)
FILL_LUMENS = 40000.0
EXPOSURE_EV100 = 8.3
CAMERA_EV100 = 9.9  # log2(4 * 4 * 60 * 100 / 100): f/4, 1/60 s, ISO 100

# The room: 12 m x 10 m, 3 m high (floor at -70.8 cm, ceiling at 2.29 m: the lamp hangs
# 30 cm below it). The walls are solid boxes, the ceiling a single-sided plane facing down,
# so that a camera above it (the top view) sees through. All tagged PtRoom: the "Room"
# setting hides them. A camera outside the walls sees them, dark.
ROOM_HALF_X_CM = 600.0
ROOM_HALF_Y_CM = 500.0
CEILING_Z_CM = 229.0
WALL_THICKNESS_CM = 10.0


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


def rotation_facing(forward: unreal.Vector, up: unreal.Vector) -> unreal.Rotator:
    """The turn (a pure rotation, no mirroring) whose X axis is ``forward`` and Z axis ``up``"""
    for roll in (0.0, 90.0, 180.0, 270.0):
        for pitch in (0.0, 90.0, 180.0, 270.0):
            for yaw in (0.0, 90.0, 180.0, 270.0):
                rotation = unreal.Rotator(roll, pitch, yaw)
                if (unreal.MathLibrary.get_forward_vector(rotation) - forward).length() < 1e-3 and (
                    unreal.MathLibrary.get_up_vector(rotation) - up
                ).length() < 1e-3:
                    return rotation
    raise RuntimeError(f"no turn takes X to {forward} and Z to {up}")


def spawn_slab(
    label: str,
    centre: unreal.Vector,
    size: unreal.Vector,
    material_path: str,
):
    """A solid box (a wall) tagged PtRoom, ``size`` in cm; the room's tag hides it"""
    slab = spawn(unreal.StaticMeshActor, label, centre)
    mesh = slab.get_editor_property("static_mesh_component")
    mesh.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Cube.Cube"))
    material = unreal.load_asset(material_path)
    if material is None:
        raise RuntimeError(f"{material_path} is missing: run import_table_materials.py")
    mesh.set_material(0, material)
    slab.set_actor_scale3d(unreal.Vector(size.x / 100.0, size.y / 100.0, size.z / 100.0))
    slab.set_editor_property("tags", [unreal.Name("PtRoom"), unreal.Name(label)])
    return slab


def spawn_ceiling(centre: unreal.Vector, size_x_cm: float, size_y_cm: float):
    """The ceiling: a plane facing down, single-sided, so that the top view sees through it"""
    rotation = rotation_facing(unreal.Vector(1.0, 0.0, 0.0), unreal.Vector(0.0, 0.0, -1.0))
    plane = spawn(unreal.StaticMeshActor, "PtCeiling", centre, rotation)
    mesh = plane.get_editor_property("static_mesh_component")
    mesh.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Plane.Plane"))
    material = unreal.load_asset("/Game/PoolTool/Materials/MI_PtCeiling")
    if material is None:
        raise RuntimeError("MI_PtCeiling is missing: run import_table_materials.py")
    mesh.set_material(0, material)
    plane.set_actor_scale3d(unreal.Vector(size_x_cm / 100.0, size_y_cm / 100.0, 1.0))
    plane.set_editor_property("tags", [unreal.Name("PtRoom"), unreal.Name("PtCeiling")])
    up = plane.get_actor_up_vector()
    if up.z > -0.99:
        raise RuntimeError(f"the ceiling faces {up}, not down")
    return plane


def build_room() -> None:
    cx, cy = TABLE_CENTRE.x, TABLE_CENTRE.y
    height = CEILING_Z_CM + TABLE_HEIGHT_CM
    mid = CEILING_Z_CM - 0.5 * height
    wall = "/Game/PoolTool/Materials/MI_PtWall"
    thick = WALL_THICKNESS_CM
    wx, wy = ROOM_HALF_X_CM, ROOM_HALF_Y_CM
    # The inner faces are the room's boundary: the slabs lie outside it.
    spawn_slab("PtWallFar", unreal.Vector(cx + wx + thick / 2, cy, mid), unreal.Vector(thick, 2 * wy + 2 * thick, height), wall)
    spawn_slab("PtWallNear", unreal.Vector(cx - wx - thick / 2, cy, mid), unreal.Vector(thick, 2 * wy + 2 * thick, height), wall)
    spawn_slab("PtWallLeft", unreal.Vector(cx, cy + wy + thick / 2, mid), unreal.Vector(2 * wx, thick, height), wall)
    spawn_slab("PtWallRight", unreal.Vector(cx, cy - wy - thick / 2, mid), unreal.Vector(2 * wx, thick, height), wall)
    spawn_ceiling(unreal.Vector(cx, cy, CEILING_Z_CM), 2 * wx, 2 * wy)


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
    floor_material = unreal.load_asset("/Game/PoolTool/Materials/MI_PtFloor")
    if floor_material is None:
        raise RuntimeError("MI_PtFloor is missing: run import_table_materials.py")
    floor_mesh.set_material(0, floor_material)

    lamp = spawn(
        unreal.RectLight,
        "PtLamp",
        unreal.Vector(TABLE_CENTRE.x, TABLE_CENTRE.y, LIGHTS_HEIGHT_CM - 2.0),
        unreal.Rotator(0.0, -90.0, 0.0),  # pitch -90: pointing down
    )
    lamp_light = lamp.get_component_by_class(unreal.RectLightComponent)
    # The canopy's glowing underside is about 2.6 m x 1.3 m. Height is the light's local Z,
    # which points along the world X axis (the table's long axis) when it looks down.
    lamp_light.set_editor_property("source_width", LAMP_WIDTH_CM)
    lamp_light.set_editor_property("source_height", LAMP_LENGTH_CM)
    lamp_light.set_editor_property("intensity_units", unreal.LightUnits.LUMENS)
    lamp_light.set_editor_property("intensity", LAMP_LUMENS)
    lamp_light.set_editor_property("use_temperature", True)
    lamp_light.set_editor_property("temperature", LAMP_KELVIN)
    lamp_light.set_editor_property("attenuation_radius", 900.0)
    lamp_light.set_editor_property("barn_door_angle", 88.0)
    lamp_light.set_editor_property("barn_door_length", 40.0)
    lamp_light.set_editor_property("specular_scale", 0.8)

    # The soft fill: a big source from high above the long side, cool and weak, with soft
    # shadows, so that the side of the table facing the player and the base are not black.
    fill = spawn(
        unreal.RectLight,
        "PtFill",
        unreal.Vector(TABLE_CENTRE.x, TABLE_CENTRE.y - 330.0, 190.0),
        unreal.Rotator(0.0, -38.0, 90.0),
    )
    fill_light = fill.get_component_by_class(unreal.RectLightComponent)
    fill_light.set_editor_property("source_width", 400.0)
    fill_light.set_editor_property("source_height", 250.0)
    fill_light.set_editor_property("intensity_units", unreal.LightUnits.LUMENS)
    fill_light.set_editor_property("intensity", FILL_LUMENS)
    fill_light.set_editor_property("use_temperature", True)
    fill_light.set_editor_property("temperature", 5600.0)
    fill_light.set_editor_property("attenuation_radius", 1200.0)
    fill_light.set_editor_property("specular_scale", 0.4)

    sky = spawn(unreal.SkyLight, "PtSkyLight", unreal.Vector(0.0, 0.0, 300.0))
    sky_light = sky.get_component_by_class(unreal.SkyLightComponent)
    sky_light.set_editor_property("intensity", 0.5)
    sky_light.set_editor_property("lower_hemisphere_is_black", False)

    exposure = spawn(
        unreal.PostProcessVolume, "PtExposure", unreal.Vector(0.0, 0.0, 0.0)
    )
    exposure.set_editor_property("unbound", True)
    settings = exposure.get_editor_property("settings")

    def setting(name: str, value) -> None:
        settings.set_editor_property(f"override_{name}", True)
        settings.set_editor_property(name, value)

    # A fixed exposure that works the same in the game and in a scene capture (the frame
    # export has no eye-adaptation history): manual exposure from the physical camera settings
    # (f/4, 1/60 s, ISO 100 = EV100 9.9) and a compensation in stops that brings it to
    # EXPOSURE_EV100: the exposure bias is subtracted from the camera's EV100.
    setting("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL)
    setting("camera_iso", 100.0)
    setting("camera_shutter_speed", 60.0)
    setting("depth_of_field_fstop", 4.0)
    setting("auto_exposure_bias", CAMERA_EV100 - EXPOSURE_EV100)
    setting("indirect_lighting_intensity", 1.8)
    setting("bloom_intensity", 0.25)
    setting("vignette_intensity", 0.25)
    setting("ambient_occlusion_intensity", 0.5)
    setting("ambient_occlusion_radius", 40.0)
    setting("lumen_scene_lighting_quality", 1.0)
    setting("lumen_final_gather_quality", 1.5)
    exposure.set_editor_property("settings", settings)

    build_room()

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
