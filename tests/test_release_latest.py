#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""scripts/release_latest_flag.py, and that the publish job asks it (3D_E-1099).

Run: python3 -I tests/test_release_latest.py
"""
import pathlib
import subprocess
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "release_latest_flag.py"
RELEASE = (ROOT / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8")


def flag(tag, published):
    out = subprocess.run([sys.executable, "-I", str(SCRIPT), tag], input="\n".join(published),
                         capture_output=True, text=True, check=True)
    return out.stdout.strip()


class LatestFlag(unittest.TestCase):
    PUBLISHED = ["v0.1.9", "v0.1.70", "v0.1.77", "v0.1.76-rc.1", "review-code-last"]

    def test_rebuilding_an_older_release_does_not_take_latest(self):
        self.assertEqual(flag("v0.1.9", self.PUBLISHED), "--latest=false")
        self.assertEqual(flag("v0.1.70", self.PUBLISHED), "--latest=false")

    def test_the_highest_release_is_latest(self):
        self.assertEqual(flag("v0.1.77", self.PUBLISHED), "--latest")
        self.assertEqual(flag("v0.1.100", self.PUBLISHED), "--latest")
        self.assertEqual(flag("v0.2.0", self.PUBLISHED), "--latest")

    def test_an_rc_tag_never_holds_or_blocks_latest(self):
        self.assertEqual(flag("v0.1.78-rc.1", self.PUBLISHED), "--latest=false")
        self.assertEqual(flag("v0.1.77", ["v0.1.78-rc.1"]), "--latest")

    def test_a_preview_suffix_sorts_below_its_release(self):
        self.assertEqual(flag("v0.1.9-preview", ["v0.1.9"]), "--latest=false")
        self.assertEqual(flag("v0.1.9", ["v0.1.9-preview"]), "--latest")

    def test_a_two_part_tag_is_that_version_with_patch_zero(self):
        self.assertEqual(flag("v1.0", self.PUBLISHED), "--latest")
        self.assertEqual(flag("v0.1", self.PUBLISHED), "--latest=false")
        self.assertEqual(flag("v0.1.77", ["v1.0"]), "--latest=false")
        self.assertEqual(flag("v1.0.0", ["v1.0"]), "--latest")

    def test_rc_tags_of_every_shape_are_accepted(self):
        for tag in ("v1.0-rc1", "v1.0-rc.1", "v1.0.0-rc1", "v1.0.0-rc.1"):
            self.assertEqual(flag(tag, self.PUBLISHED), "--latest=false", tag)

    def test_what_is_no_version_is_refused(self):
        for tag in ("v1", "v1.", "v1.0.0.0", "1.0", "vnext", "v1.0-", "review-code-last"):
            with self.assertRaises(subprocess.CalledProcessError, msg=tag):
                flag(tag, self.PUBLISHED)


class PublishJob(unittest.TestCase):
    def test_publish_takes_latest_from_the_script(self):
        publish = RELEASE[RELEASE.index("\n  publish:"):]
        self.assertIn("scripts/release_latest_flag.py", publish)
        # The line for every tag that is not an -rc one passes the answer on.
        self.assertRegex(publish, r'\*\)\s+gh release edit "\$TAG" --draft=false "\$latest" ')
        self.assertNotRegex(publish, r"--draft=false --latest ")


if __name__ == "__main__":
    unittest.main()
