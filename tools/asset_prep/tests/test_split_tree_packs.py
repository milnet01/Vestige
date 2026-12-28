#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""split_tree_packs' texture downscale, without Blender or ImageMagick (3D_E-1296).

Run: python3 -I tools/asset_prep/tests/test_split_tree_packs.py
"""
import importlib.util
import pathlib
import sys
import tempfile
import types
import unittest
from unittest import mock

SCRIPT = pathlib.Path(__file__).resolve().parents[1] / "split_tree_packs.py"

# Blender's own modules: only the names the script imports.
with mock.patch.dict(sys.modules, {"bpy": types.ModuleType("bpy"),
                                   "mathutils": types.SimpleNamespace(Vector=tuple)}):
    spec = importlib.util.spec_from_file_location("split_tree_packs", SCRIPT)
    packs = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(packs)


class Downscale(unittest.TestCase):
    def test_every_exported_image_format_is_capped(self):
        with tempfile.TemporaryDirectory() as d:
            species = pathlib.Path(d)
            for name in ("bark.png", "leaf.jpg", "twig.JPEG", "card_billboard.jpg", "mesh.bin"):
                (species / name).touch()
            with mock.patch.object(packs.subprocess, "run") as run:
                packs.downscale_written([species])
        capped = {pathlib.Path(a).name: call.args[0][2]
                  for call in run.call_args_list for a in call.args[0][3:]}
        self.assertEqual(capped, {"bark.png": "1024x1024>", "leaf.jpg": "1024x1024>",
                                  "twig.JPEG": "1024x1024>", "card_billboard.jpg": "512x512>"})


if __name__ == "__main__":
    unittest.main()
