#!/usr/bin/env python3
"""Make the lower-detail models of the rocks and logs the scatter brush paints.

    blender-5.3 --background --python tools/asset_prep/make_scatter_lods.py

For each model in MODELS this writes <name>_lod1.gltf, _lod2 and _lod3 beside it,
collapse-decimated to the triangle counts in LEVELS. They use the original's
material and image files, so only a small .bin is added per level.
The pebble is a rock pulled most of the way into a ball first, at PEBBLE_LEVELS only.
engine/environment/scatter_palette.cpp picks between them by distance.
"""
import json
import pathlib

import bpy

NATURE = pathlib.Path(__file__).resolve().parents[2] / "assets/models/nature/gameready"
MODELS = ["rocks/rock_moss_set_01_rock03", "rocks/rock_moss_set_01_rock01", "logs/dead_tree_trunk"]
LEVELS = {1: 1200, 2: 250, 3: 60}  # level -> triangles
PEBBLE_SOURCE = "rocks/rock_moss_set_01_rock03"
PEBBLE = "rocks/rock_moss_set_01_pebble"
PEBBLE_LEVELS = (2, 3)  # painted by the hundred and small on screen, so no fuller model
PEBBLE_SHAPE = (1.0, 0.8, 0.6)  # length, width and height


def triangles(mesh):
    return sum(len(p.vertices) - 2 for p in mesh.polygons)


def hull_of(source, target):
    """A closed shell of so many triangles round the source, with its texture
    coordinates. They smear at the texture's seams, so it is for far away only."""
    shell = source.copy()
    shell.data = source.data.copy()
    bpy.context.collection.objects.link(shell)
    bpy.ops.object.select_all(action="DESELECT")
    shell.select_set(True)
    bpy.context.view_layer.objects.active = shell
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.convex_hull()
    bpy.ops.object.mode_set(mode="OBJECT")
    decimate(shell, target)
    copier = shell.modifiers.new(name="uv", type="DATA_TRANSFER")
    copier.object = source
    copier.use_loop_data = True
    copier.data_types_loops = {"UV"}
    copier.loop_mapping = "POLYINTERP_NEAREST"
    bpy.ops.object.modifier_apply(modifier=copier.name)
    if shell.data.has_custom_normals:
        bpy.ops.mesh.customdata_custom_splitnormals_clear()
    shell.data.shade_smooth()
    return shell


def weld(distance):
    """Join the active object's vertices that are closer than this."""
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.remove_doubles(threshold=distance)
    bpy.ops.object.mode_set(mode="OBJECT")


def decimate(obj, target):
    modifier = obj.modifiers.new(name="decimate", type="DECIMATE")
    modifier.ratio = min(1.0, target / triangles(obj.data))
    bpy.ops.object.modifier_apply(modifier=modifier.name)


def round_off(obj):
    """Shape a rock like a stone worn smooth, a little sunk into the ground."""
    corners = [obj.data.vertices[0].co.copy() for _ in range(2)]
    for vertex in obj.data.vertices:
        for axis in range(3):
            corners[0][axis] = min(corners[0][axis], vertex.co[axis])
            corners[1][axis] = max(corners[1][axis], vertex.co[axis])
    middle = (corners[0] + corners[1]) / 2
    half = (corners[1] - corners[0]) / 2
    for vertex in obj.data.vertices:
        unit = vertex.co - middle
        for axis in range(3):
            unit[axis] /= half[axis]
        unit = unit.lerp(unit.normalized(), 0.8)
        for axis in range(3):
            unit[axis] *= PEBBLE_SHAPE[axis]
        vertex.co = unit
    obj.location = (0.0, 0.0, 0.7 * PEBBLE_SHAPE[2])
    # The file's normals are those of the old shape.
    if obj.data.has_custom_normals:
        bpy.ops.mesh.customdata_custom_splitnormals_clear()
    obj.data.shade_smooth()


def make_level(source, name, level, target):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(source))
    (obj,) = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    before = triangles(obj.data)
    # A file splits vertices along texture seams, and those would tear open.
    # The importer's own welding leaves the ones whose normals differ.
    weld(1e-4 * max(obj.dimensions))
    if name == PEBBLE:
        round_off(obj)
    full = obj.data.copy()
    decimate(obj, target)
    if triangles(obj.data) > 1.2 * target:
        # Collapsing stops early on a scan of many sheets, and tears it open.
        obj.data = full
        obj = hull_of(obj, target)

    out = NATURE / f"{name}_lod{level}.gltf"
    bpy.ops.export_scene.gltf(filepath=str(out), export_format="GLTF_SEPARATE", use_selection=True,
                              export_yup=True, export_image_format="NONE", export_animations=False)

    # Point it at the original's material, whose images are already shipped.
    original = json.loads(source.read_text())
    made = json.loads(out.read_text())
    for key in ("materials", "textures", "images", "samplers", "extensionsUsed"):
        made.pop(key, None)
        if key in original:
            made[key] = original[key]
    material = original["meshes"][0]["primitives"][0]["material"]
    for mesh in made["meshes"]:
        for primitive in mesh["primitives"]:
            primitive["material"] = material
    out.write_text(json.dumps(made, indent=1) + "\n")
    print(f"[{out.name}] {before} -> {triangles(obj.data)} triangles")


for model in MODELS:
    for level, target in LEVELS.items():
        make_level(NATURE / f"{model}.gltf", model, level, target)
for level in PEBBLE_LEVELS:
    make_level(NATURE / f"{PEBBLE_SOURCE}.gltf", PEBBLE, level, LEVELS[level])
