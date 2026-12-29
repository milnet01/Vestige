#!/usr/bin/env python3
"""Make the lower-detail models of the rocks and logs the scatter brush paints.

    blender-5.3 --background --python tools/asset_prep/make_scatter_lods.py

For each model in MODELS this writes <name>_lod1.gltf, _lod2 and _lod3 beside it,
collapse-decimated to the triangle counts in LEVELS. They use the original's
material and image files, so only a small .bin is added per level.
engine/environment/scatter_palette.cpp picks between them by distance.
"""
import json
import pathlib

import bpy

NATURE = pathlib.Path(__file__).resolve().parents[2] / "assets/models/nature/gameready"
MODELS = ["rocks/rock_moss_set_01_rock03", "rocks/rock_moss_set_01_rock01", "logs/dead_tree_trunk"]
LEVELS = {1: 1200, 2: 250, 3: 60}  # level -> triangles


def triangles(mesh):
    return sum(len(p.vertices) - 2 for p in mesh.polygons)


def make_level(source, level, target):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    # Welded: a file splits vertices along texture seams, and those would tear open.
    bpy.ops.import_scene.gltf(filepath=str(source), merge_vertices=True)
    (obj,) = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    before = triangles(obj.data)
    modifier = obj.modifiers.new(name="decimate", type="DECIMATE")
    modifier.ratio = target / before
    bpy.ops.object.modifier_apply(modifier=modifier.name)

    out = source.with_name(f"{source.stem}_lod{level}.gltf")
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
        make_level(NATURE / f"{model}.gltf", level, target)
