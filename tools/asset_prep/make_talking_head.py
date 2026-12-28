#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Build a stylised talking bust with ARKit-named blend shapes (3D_E-1250).

Nothing is downloaded: the head is a shaped sphere, and the eyes, lids, brows
and mouth are parts laid on its surface. So the output carries no third-party
licence.

Runs under Blender headless (invisible):

    blender-5.2 --background --python tools/asset_prep/make_talking_head.py
    blender-5.2 --background --python tools/asset_prep/make_talking_head.py -- --preview DIR

Writes assets/models/talking_head.glb. Every run gives the same model. --preview
also renders a few poses with Cycles on the CPU.

The bust stands on its base at the origin, in metres, glTF Y up, facing +Z.
"Left" in a shape's name is the character's own left (+X), as ARKit has it.
"""
import argparse
import math
import pathlib
import sys

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

REPO_OUT = pathlib.Path(__file__).resolve().parents[2] / "assets/models/talking_head.glb"

# Blender space while building: x = character's left, -y = forward, z = up, with
# the middle of the head at the origin. All sizes in metres.
HEAD = np.array([0.077, 0.096, 0.118])
BASE_Z = -0.300                       # the bust's base, below the head's middle
EYE_X, EYE_Z, EYE_R = 0.031, 0.012, 0.0150
LID_R = EYE_R + 0.0018
MOUTH_Z, MOUTH_W, LIP_R = -0.056, 0.026, 0.0046

MATERIALS = {
    # name: (linear base colour, roughness)
    "skin": ((0.55, 0.30, 0.20), 0.6),
    "hair": ((0.035, 0.020, 0.012), 0.75),
    "eye_white": ((0.80, 0.80, 0.78), 0.25),
    "iris": ((0.05, 0.16, 0.24), 0.2),
    "pupil": ((0.004, 0.004, 0.004), 0.15),
    "lips": ((0.42, 0.12, 0.10), 0.45),
    "mouth": ((0.030, 0.006, 0.006), 0.8),
    "teeth": ((0.72, 0.70, 0.64), 0.35),
    "tongue": ((0.40, 0.10, 0.10), 0.5),
    "robe": ((0.12, 0.17, 0.30), 0.85),
}
MATERIAL_INDEX = {name: i for i, name in enumerate(MATERIALS)}


def smooth(low, high, value):
    t = np.clip((np.asarray(value, float) - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def bump(p, centre, sigma):
    """1 at centre (x, z), falling off as a bell; forward half of the head only."""
    d = ((p[:, 0] - centre[0]) / sigma[0]) ** 2 + ((p[:, 2] - centre[1]) / sigma[1]) ** 2
    return np.exp(-0.5 * d) * (p[:, 1] < 0.0)


def side(x, left):
    """1 on the named side of the face, 0 on the other, blended at the middle."""
    x = np.asarray(x, float)
    return smooth(-0.008, 0.008, x if left else -x)


class Model:
    """Vertices, faces and one displaced copy of the vertices per blend shape."""

    def __init__(self):
        self.rest, self.faces, self.face_materials = [], [], []
        self.shapes = {}
        self.count = 0

    def add(self, rest, faces, materials, shapes=None):
        """materials: one name for all faces, or one per face."""
        names = [materials] * len(faces) if isinstance(materials, str) else materials
        self.rest.append(rest)
        self.faces += [tuple(i + self.count for i in f) for f in faces]
        self.face_materials += [MATERIAL_INDEX[n] for n in names]
        for name, moved in (shapes or {}).items():
            self.shapes.setdefault(name, []).append((self.count, moved))
        self.count += len(rest)


def grid_faces(rows, cols, wrap=False):
    faces = []
    for r in range(rows - 1):
        for c in range(cols if wrap else cols - 1):
            n = (c + 1) % cols
            faces.append((r * cols + c, r * cols + n, (r + 1) * cols + n, (r + 1) * cols + c))
    return faces


# --- The head's skin and hair ------------------------------------------------

def head_grid(rows=44, cols=64):
    """Directions over a sphere, poles at the top and the bottom."""
    lat = np.linspace(0.0, math.pi, rows)
    lon = np.linspace(0.0, 2.0 * math.pi, cols, endpoint=False)
    lat, lon = np.meshgrid(lat, lon, indexing="ij")
    d = np.stack([np.sin(lat) * np.sin(lon), -np.sin(lat) * np.cos(lon), np.cos(lat)], axis=-1)
    return d.reshape(-1, 3), grid_faces(rows, cols, wrap=True)


def shape_head(d):
    p = d * HEAD
    low = smooth(0.0, 1.0, -d[:, 2])
    p[:, 0] *= 1.0 - 0.34 * low                                     # jaw narrows
    p[:, 1] -= 0.010 * low * (d[:, 1] < 0.0)                        # chin comes forward
    p[:, 1] += 0.012 * smooth(0.0, 1.0, d[:, 1]) * smooth(-0.3, 0.6, d[:, 2])   # back of the skull
    p[:, 1] += 0.010 * (bump(p, (EYE_X, EYE_Z), (0.015, 0.012))
                        + bump(p, (-EYE_X, EYE_Z), (0.015, 0.012)))  # sockets
    p[:, 1] -= 0.005 * (bump(p, (0.030, 0.034), (0.020, 0.006))
                        + bump(p, (-0.030, 0.034), (0.020, 0.006)))  # brow ridge
    p[:, 1] -= 0.010 * bump(p, (0.0, 0.004), (0.006, 0.018))        # bridge of the nose
    p[:, 1] -= 0.020 * bump(p, (0.0, -0.022), (0.0085, 0.0085))     # its tip
    p[:, 1] -= 0.005 * (bump(p, (0.012, -0.026), (0.0055, 0.005))
                        + bump(p, (-0.012, -0.026), (0.0055, 0.005)))   # nostrils
    p[:, 1] -= 0.005 * bump(p, (0.0, -0.090), (0.014, 0.010))       # chin
    return p


def hair_mask(d):
    """1 where hair grows, else 0. Its edges follow the grid's own rows and
    columns, so the hairline is clean without a finer mesh."""
    turned = np.degrees(np.abs(np.arctan2(d[:, 0], -d[:, 1])))    # 0 ahead, 180 behind
    hairline = np.select([turned < 76.0, turned < 100.0, turned < 112.0], [0.60, 0.05, -0.10], -0.36)
    return (d[:, 2] > hairline).astype(float)


def jaw_drop(p):
    """Displacement of skin for a fully open jaw."""
    w = smooth(MOUTH_Z + 0.004, MOUTH_Z - 0.020, p[:, 2]) * smooth(0.050, -0.020, p[:, 1])
    out = np.zeros_like(p)
    out[:, 2] = -0.024 * w
    out[:, 1] = 0.004 * w
    return out


def skin_shapes(p):
    def along(axis, amount, *bumps):
        moved = p.copy()
        moved[:, axis] += amount * sum(bumps)
        return moved

    shapes = {"jawOpen": p + jaw_drop(p)}
    jaw = smooth(MOUTH_Z + 0.010, MOUTH_Z - 0.020, p[:, 2]) * smooth(0.040, -0.030, p[:, 1])
    shapes["jawForward"] = along(1, -0.008, jaw)
    for name, sign in (("Left", 1.0), ("Right", -1.0)):
        cheek = bump(p, (sign * 0.040, -0.022), (0.014, 0.012))
        shapes["cheekSquint" + name] = along(1, -0.005, cheek)
        shapes["mouthSmile" + name] = along(1, -0.004, bump(p, (sign * 0.040, -0.034), (0.012, 0.012)))
        shapes["noseSneer" + name] = along(2, 0.005, bump(p, (sign * 0.012, -0.022), (0.007, 0.010)))
        shapes["browDown" + name] = along(1, -0.003, bump(p, (sign * 0.018, 0.034), (0.012, 0.007)))
    return shapes


# --- Parts laid on the face --------------------------------------------------

class Surface:
    """Finds the skin in front of a point of the face, for a given head pose."""

    def __init__(self, points, faces):
        self.tree = BVHTree.FromPolygons([Vector(p) for p in points], faces)

    def place(self, x, z, lift):
        """Points at (x, z) of the face, lift in front of the skin."""
        out = np.empty((len(x), 3))
        for i, (px, pz, pl) in enumerate(zip(x, z, np.broadcast_to(lift, len(x)), strict=True)):
            hit = self.tree.ray_cast(Vector((px, -1.0, pz)), Vector((0.0, 1.0, 0.0)))[0]
            out[i] = (px, (hit.y if hit else 0.0) - pl, pz)
        return out


def add_eyes(model, surface):
    for name, sign in (("Left", 1.0), ("Right", -1.0)):
        skin_y = surface.place([sign * EYE_X], [EYE_Z], 0.0)[0][1]
        centre = np.array([sign * EYE_X, skin_y + EYE_R * 0.42, EYE_Z])
        add_eyeball(model, centre, name, sign)
        add_lids(model, centre, name)


def add_eyeball(model, centre, name, sign):
    # Rings around the line of sight; the breaks fall on pupil and iris edges.
    angles = np.radians([0.0, 7.0, 13.0, 20.0, 28.0, 45.0, 65.0, 90.0, 120.0])
    segments = 20
    turn = np.linspace(0.0, 2.0 * math.pi, segments, endpoint=False)
    a, t = np.meshgrid(angles, turn, indexing="ij")
    local = np.stack([np.sin(a) * np.cos(t), -np.cos(a), np.sin(a) * np.sin(t)],
                     axis=-1).reshape(-1, 3) * EYE_R
    faces = [f[::-1] for f in grid_faces(len(angles), segments, wrap=True)]
    ring_material = ["pupil"] * 2 + ["iris"] * 2 + ["eye_white"] * 4
    materials = [ring_material[i // segments] for i in range(len(faces))]

    def looking(yaw_deg, pitch_deg):
        """Turned by yaw towards the character's left and pitch up."""
        yaw, pitch = math.radians(yaw_deg), math.radians(pitch_deg)
        x, y, z = local.T
        y, z = y * math.cos(pitch) + z * math.sin(pitch), z * math.cos(pitch) - y * math.sin(pitch)
        x, y = x * math.cos(yaw) - y * math.sin(yaw), y * math.cos(yaw) + x * math.sin(yaw)
        return np.stack([x, y, z], axis=-1) + centre

    # The angles EyeController takes a full weight for.
    model.add(local + centre, faces, materials, {
        "eyeLookOut" + name: looking(sign * 35.0, 0.0),
        "eyeLookIn" + name: looking(sign * -35.0, 0.0),
        "eyeLookUp" + name: looking(0.0, 25.0),
        "eyeLookDown" + name: looking(0.0, -25.0),
    })


def add_lids(model, centre, name):
    across = np.radians(np.linspace(-88.0, 88.0, 17))
    rows = np.linspace(0.0, 1.0, 7)

    def lid(edge_deg, root_deg):
        """A piece of sphere hinged at the eye's corners, from edge to root."""
        elevation = np.radians(edge_deg + (root_deg - edge_deg) * rows)
        e, a = np.meshgrid(elevation, across, indexing="ij")
        p = np.stack([np.sin(a), -np.cos(a) * np.cos(e), np.cos(a) * np.sin(e)], axis=-1)
        return p.reshape(-1, 3) * LID_R + centre

    faces = grid_faces(len(rows), len(across))
    model.add(lid(26.0, 110.0), faces, "skin", {
        "eyeBlink" + name: lid(-20.0, 110.0),
        "eyeSquint" + name: lid(12.0, 110.0),
        "eyeWide" + name: lid(44.0, 110.0),
    })
    model.add(lid(-30.0, -110.0), [f[::-1] for f in faces], "skin", {
        "eyeBlink" + name: lid(-20.0, -110.0),
        "eyeSquint" + name: lid(-12.0, -110.0),
        "eyeWide" + name: lid(-34.0, -110.0),
        "cheekSquint" + name: lid(-22.0, -110.0),
    })


def tube(place, x, z, radius, lift, segments=8):
    """A tube along a line on the face, as a grid of points."""
    turn = np.linspace(0.0, 2.0 * math.pi, segments, endpoint=False)
    spine = place(x, z, lift)
    slope = np.arctan2(np.gradient(z), np.gradient(x))
    points = np.empty((len(x), segments, 3))
    for i in range(len(x)):
        up = np.array([-math.sin(slope[i]), 0.0, math.cos(slope[i])])
        front = np.array([0.0, -1.0, 0.0])
        points[i] = spine[i] + radius[i] * (np.outer(np.cos(turn), up)
                                            + np.outer(np.sin(turn), front))
    return points.reshape(-1, 3)


def add_brows(model, surface):
    t = np.linspace(0.0, 1.0, 13)           # 0 at the nose, 1 at the temple
    radius = 0.0042 * np.sqrt(np.clip(1.0 - (2.0 * t - 1.0) ** 4, 0.0, 1.0)) * (1.0 - 0.35 * t) + 0.0004
    for name, sign in (("Left", 1.0), ("Right", -1.0)):
        def brow(inner=0.0, outer=0.0, pinch=0.0):
            x = sign * (0.013 - pinch * (1.0 - t) + 0.036 * t)
            z = EYE_Z + 0.024 + 0.006 * np.sin(math.pi * np.minimum(t * 1.15, 1.0)) \
                + inner * (1.0 - t) ** 1.2 + outer * t
            return tube(surface.place, x, z, radius, 0.0022)

        faces = grid_faces(len(t), 8, wrap=True)
        shapes = {
            "browDown" + name: brow(inner=-0.011, outer=-0.002, pinch=0.004),
            "browOuterUp" + name: brow(outer=0.012, inner=0.002),
            "browInnerUp": brow(inner=0.012),
            "noseSneer" + name: brow(inner=-0.004),
        }
        model.add(brow(), faces, "hair", shapes)


def mouth_line(pose, t):
    """Where the lips are: x, upper z, lower z, lip radius and lift, for t in -1..1."""
    x = MOUTH_W * t * pose.get("width", 1.0)
    arch = np.sqrt(np.clip(1.0 - t * t, 0.0, 1.0))
    radius = (LIP_R * arch + 0.0012) * pose.get("thick", 1.0)
    upper = MOUTH_Z + radius * 0.92 + 0.0015 * arch * (1.0 - 0.6 * np.exp(-(t / 0.18) ** 2))
    lower = MOUTH_Z - radius * 0.92
    lift = 0.0020 + pose.get("out", 0.0) * arch
    upper = upper + pose.get("round", 0.0) * arch
    lower = lower - pose.get("round", 0.0) * arch
    jaw = pose.get("jaw", 0.0)
    lower = lower - 0.024 * jaw * arch
    corners = -0.006 * jaw * (1.0 - arch)
    upper, lower = upper + corners, lower + corners
    lower = lower + pose.get("shrug", 0.0) * arch
    for name, left in (("Left", True), ("Right", False)):
        w = side(MOUTH_W * t, left)
        corner = np.abs(t) ** 2.0 * w
        up, out = pose.get("corner" + name, (0.0, 0.0))
        upper, lower = upper + up * corner, lower + up * corner
        x = x + (out if left else -out) * corner
        upper = upper + pose.get("upperUp" + name, 0.0) * arch * w
        lower = lower - pose.get("lowerDown" + name, 0.0) * arch * w
    return x, upper, lower, radius, lift


def add_mouth(model, rest_surface, jaw_surface):
    t = np.sin(np.linspace(-math.pi / 2.0, math.pi / 2.0, 25))   # closer together at the corners

    poses = {
        "jawOpen": {"jaw": 1.0},
        "mouthClose": {"thick": 0.88},
        "mouthFunnel": {"width": 0.74, "out": 0.006, "round": 0.005},
        "mouthPucker": {"width": 0.55, "out": 0.008, "thick": 1.12, "round": 0.001},
        "mouthShrugLower": {"shrug": 0.003, "out": 0.002},
        "jawForward": {"out": 0.008},
    }
    for name in ("Left", "Right"):
        poses["mouthSmile" + name] = {"corner" + name: (0.011, 0.006)}
        poses["mouthFrown" + name] = {"corner" + name: (-0.011, 0.001)}
        poses["mouthStretch" + name] = {"corner" + name: (-0.002, 0.009)}
        poses["mouthPress" + name] = {"thick": 0.86}
        poses["mouthLowerDown" + name] = {"lowerDown" + name: 0.008}
        poses["mouthUpperUp" + name] = {"upperUp" + name: 0.006}
        poses["noseSneer" + name] = {"upperUp" + name: 0.0025}

    def parts(pose):
        """Upper lip, lower lip, dark inside, teeth, tongue: one grid of points each."""
        surface = jaw_surface if pose.get("jaw") else rest_surface
        x, upper, lower, radius, lift = mouth_line(pose, t)
        arch = np.sqrt(np.clip(1.0 - t * t, 0.0, 1.0))
        out = [tube(surface.place, x, upper, radius, lift),
               tube(surface.place, x, lower, radius, lift)]

        def sheet(top, bottom, height):
            rows = np.linspace(0.0, 1.0, 5)
            return np.concatenate([surface.place(x, top + (bottom - top) * r, height) for r in rows])

        out.append(sheet(upper, lower, 0.0006))
        # Teeth hang from the upper lip and the tongue lies on the lower one, so
        # both hide behind the lips while the mouth is shut.
        teeth = 0.0095 * smooth(0.0, 0.5, arch)
        out.append(sheet(upper, upper - teeth, 0.0012))
        tongue = 0.0065 * smooth(0.45, 0.9, arch) + pose.get("tongue", 0.0) * smooth(0.6, 1.0, arch)
        out.append(sheet(lower + tongue, lower, 0.0010 + pose.get("tongue", 0.0) * 0.15))
        return out

    poses["tongueOut"] = {"tongue": 0.010}
    rest = parts({})
    moved = {name: parts(pose) for name, pose in poses.items()}
    tube_faces = grid_faces(len(t), 8, wrap=True)
    sheet_faces = grid_faces(5, len(t))
    for i, material in enumerate(("lips", "lips", "mouth", "teeth", "tongue")):
        faces = tube_faces if i < 2 else [f[::-1] for f in sheet_faces]
        model.add(rest[i], faces, material, {name: p[i] for name, p in moved.items()})


# --- The parts that never move -----------------------------------------------

def add_ears(model):
    d, faces = head_grid(10, 14)
    for sign in (1.0, -1.0):
        p = d * np.array([0.008, 0.014, 0.022])
        p[:, 1] += 0.25 * p[:, 2]
        p[:, 0] += sign * 0.004 * smooth(-0.005, 0.014, p[:, 1])     # the rim stands out
        model.add(p + np.array([sign * 0.076, 0.006, -0.004]), [f[::-1] for f in faces], "skin")


def add_bust(model):
    """Neck and robed shoulders, turned as rings from the base up."""
    # height above the base, half width, half depth, how far back
    rings = [(0.0, 0.080, 0.062, 0.012), (0.012, 0.090, 0.068, 0.012), (0.05, 0.118, 0.074, 0.012),
             (0.10, 0.142, 0.076, 0.014), (0.125, 0.136, 0.072, 0.015), (0.142, 0.110, 0.066, 0.016),
             (0.155, 0.078, 0.060, 0.016), (0.166, 0.057, 0.055, 0.014),
             (0.164, 0.048, 0.049, 0.013), (0.150, 0.045, 0.046, 0.013)]
    turn = np.linspace(0.0, 2.0 * math.pi, 36, endpoint=False)

    def lathe(profile):
        return np.concatenate([np.stack([w * np.sin(turn), back - d * np.cos(turn),
                                         np.full_like(turn, BASE_Z + z)], axis=-1)
                               for z, w, d, back in profile])

    model.add(lathe(rings), grid_faces(len(rings), 36, wrap=True), "robe")
    neck = [(0.140, 0.043, 0.045, 0.013), (0.170, 0.041, 0.043, 0.013), (0.20, 0.040, 0.042, 0.012),
            (0.245, 0.042, 0.045, 0.008)]
    model.add(lathe(neck), grid_faces(len(neck), 36, wrap=True), "skin")


def build_model():
    model = Model()
    d, faces = head_grid()
    p = shape_head(d)
    hair = hair_mask(d)
    skin_rest = Surface(p, faces)
    skin_jaw = Surface(p + jaw_drop(p), faces)
    haired = p + d * (0.007 * hair)[:, None]
    materials = ["hair" if np.mean(hair[list(f)]) > 0.5 else "skin" for f in faces]
    model.add(haired, [f[::-1] for f in faces], materials, skin_shapes(haired))
    add_ears(model)
    add_eyes(model, skin_rest)
    add_brows(model, skin_rest)
    add_mouth(model, skin_rest, skin_jaw)
    add_bust(model)
    return model


# --- Into Blender and out ----------------------------------------------------

def make_object(model):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    lift = np.array([0.0, 0.0, -BASE_Z])
    rest = np.concatenate(model.rest) + lift
    mesh = bpy.data.meshes.new("TalkingHead")
    mesh.from_pydata(rest.tolist(), [], model.faces)
    for name, (colour, roughness) in MATERIALS.items():
        material = bpy.data.materials.new("head_" + name)
        material.use_nodes = True
        shader = material.node_tree.nodes["Principled BSDF"]
        shader.inputs["Base Color"].default_value = (*colour, 1.0)
        shader.inputs["Roughness"].default_value = roughness
        mesh.materials.append(material)
    mesh.polygons.foreach_set("material_index", model.face_materials)
    mesh.polygons.foreach_set("use_smooth", [True] * len(mesh.polygons))

    obj = bpy.data.objects.new("TalkingHead", mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj.shape_key_add(name="Basis")
    for name in sorted(model.shapes):
        moved = rest.copy()
        for start, points in model.shapes[name]:
            moved[start:start + len(points)] = points + lift
        key = obj.shape_key_add(name=name, from_mix=False)
        key.data.foreach_set("co", moved.ravel())

    # Merges the points a grid piles up at the poles, keeping the shape keys.
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.dissolve_degenerate(threshold=1e-6)
    bpy.ops.object.mode_set(mode="OBJECT")
    return obj


def export(obj, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=str(path), export_format="GLB", use_selection=True,
                              export_animations=False, export_morph=True, export_morph_normal=True,
                              export_texcoords=False, export_yup=True)
    print(f"{path}: {len(obj.data.vertices)} points, {len(obj.data.shape_keys.key_blocks) - 1} shapes, "
          f"{path.stat().st_size // 1024} KiB")


PREVIEWS = {
    "neutral": {},
    "happy": {"mouthSmileLeft": 0.7, "mouthSmileRight": 0.7, "cheekSquintLeft": 0.5,
              "cheekSquintRight": 0.5, "eyeSquintLeft": 0.3, "eyeSquintRight": 0.3, "jawOpen": 0.1,
              "mouthUpperUpLeft": 0.2, "mouthUpperUpRight": 0.2},
    "surprised": {"browInnerUp": 0.8, "browOuterUpLeft": 0.8, "browOuterUpRight": 0.8,
                  "eyeWideLeft": 0.9, "eyeWideRight": 0.9, "jawOpen": 0.6,
                  "mouthStretchLeft": 0.3, "mouthStretchRight": 0.3},
    "angry": {"browDownLeft": 0.8, "browDownRight": 0.8, "eyeWideLeft": 0.3, "eyeWideRight": 0.3,
              "eyeSquintLeft": 0.4, "eyeSquintRight": 0.4, "noseSneerLeft": 0.5, "noseSneerRight": 0.5,
              "mouthPressLeft": 0.5, "mouthPressRight": 0.5, "jawForward": 0.2},
    "blink_oo": {"eyeBlinkLeft": 1.0, "eyeBlinkRight": 1.0, "mouthPucker": 0.7, "mouthFunnel": 0.5,
                 "jawOpen": 0.15},
    "look_left_aa": {"eyeLookOutLeft": 1.0, "eyeLookInRight": 1.0, "jawOpen": 0.7,
                     "mouthLowerDownLeft": 0.5, "mouthLowerDownRight": 0.5},
}


def preview(obj, folder):
    scene = bpy.context.scene
    folder.mkdir(parents=True, exist_ok=True)
    camera = bpy.data.objects.new("Camera", bpy.data.cameras.new("Camera"))
    camera.data.lens = 85
    camera.location = (0.30, -1.0, 0.36)
    camera.rotation_euler = (Vector((0.0, -0.05, 0.27)) - camera.location).to_track_quat("-Z", "Y").to_euler()
    scene.collection.objects.link(camera)
    scene.camera = camera
    sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", "SUN"))
    sun.data.energy = 3.0
    sun.rotation_euler = (math.radians(50.0), 0.0, math.radians(35.0))
    scene.collection.objects.link(sun)
    scene.world = bpy.data.worlds.new("World")
    scene.world.color = (0.25, 0.27, 0.30)
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 24
    scene.render.resolution_x = scene.render.resolution_y = 480
    for name, weights in PREVIEWS.items():
        for key in obj.data.shape_keys.key_blocks[1:]:
            key.value = weights.get(key.name, 0.0)
        scene.render.filepath = str(folder / f"{name}.png")
        bpy.ops.render.render(write_still=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--preview", type=pathlib.Path, metavar="DIR")
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    args = parser.parse_args(argv)
    obj = make_object(build_model())
    export(obj, REPO_OUT)
    if args.preview:
        preview(obj, args.preview.resolve())


if __name__ == "__main__":
    main()
