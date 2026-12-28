#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Offline checks for the asset fetchers (3D_E-1296): no network, local servers only.

Run: python3 -I tools/asset_prep/tests/test_fetch_hardening.py
"""
import importlib.util
import io
import json
import pathlib
import tempfile
import threading
import unittest
import zipfile
from http.server import BaseHTTPRequestHandler, HTTPServer
from unittest import mock

HERE = pathlib.Path(__file__).resolve().parent
PREP = HERE.parent


def load(name: str):
    spec = importlib.util.spec_from_file_location(name, PREP / (name + ".py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


ph = load("fetch_polyhaven_trees")
sk = load("fetch_sketchfab_trees")


class PolyHavenFetcher(unittest.TestCase):
    def run_fetch(self, include):
        """Run fetch_asset against a fake API; return (library dir, files written elsewhere)."""
        meta = json.dumps({"gltf": {"1k": {"gltf": {"url": "https://x/a.gltf", "include": include}}}}).encode()

        def fake_get(url):
            return meta if url.startswith("https://api.polyhaven.com") else b"data"

        tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__("shutil").rmtree(tmp, ignore_errors=True))
        with mock.patch.object(ph, "_get", fake_get), \
                mock.patch.object(ph, "LIB_TREES", tmp / "lib"), \
                mock.patch.object(ph, "NATURE_LOCAL", tmp / "local"):
            (tmp / "local").mkdir()
            ph.fetch_asset("t", "1k")
        return tmp

    def test_dotdot_key_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            marker = pathlib.Path(d) / "escaped.bin"
            with self.assertRaises(ValueError):
                self.run_fetch({"../../../" + str(marker).lstrip("/"): {"url": "https://x/b"}})
            self.assertFalse(marker.exists())

    def test_absolute_key_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            marker = pathlib.Path(d) / "abs.bin"
            with self.assertRaises(ValueError):
                self.run_fetch({str(marker): {"url": "https://x/b"}})
            self.assertFalse(marker.exists())

    def test_normal_key_is_written(self):
        tmp = self.run_fetch({"textures/a.jpg": {"url": "https://x/b"}})
        self.assertTrue((tmp / "lib" / "t_1k_gltf" / "textures" / "a.jpg").exists())

    def test_file_url_is_refused(self):
        with tempfile.NamedTemporaryFile() as f:
            with self.assertRaises(ValueError):
                ph._get(pathlib.Path(f.name).as_uri())


class SketchfabFetcher(unittest.TestCase):
    def test_file_url_is_refused(self):
        with tempfile.NamedTemporaryFile() as f:
            with self.assertRaises(ValueError):
                sk._get(pathlib.Path(f.name).as_uri())

    def test_oversize_archive_is_not_extracted(self):
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as z:
            z.writestr("a.bin", b"x" * 4096)
        info = json.dumps({"gltf": {"url": "https://x/z"}}).encode()

        def fake_get(url, token=None):
            return info if "api.sketchfab.com" in url else buf.getvalue()

        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            with mock.patch.object(sk, "_get", fake_get), \
                    mock.patch.object(sk, "NATURE_LOCAL", root / "local"), \
                    mock.patch.object(sk, "LIB_TREES", root / "lib"), \
                    mock.patch.object(sk, "MAX_UNZIPPED_BYTES", 1024, create=True):
                (root / "local").mkdir()
                with self.assertRaises(RuntimeError):
                    sk.fetch_pack("p", "uid", "page", "tok")
            self.assertEqual([p for p in (root / "lib").rglob("*") if p.is_file()], [])

    def test_token_not_sent_to_another_host(self):
        seen = {}

        class Target(BaseHTTPRequestHandler):
            def do_GET(self):
                seen["auth"] = self.headers.get("Authorization")
                self.send_response(200)
                self.end_headers()
                self.wfile.write(b"ok")

            def log_message(self, *a):
                pass

        target = HTTPServer(("127.0.0.1", 0), Target)
        target_url = f"http://127.0.0.1:{target.server_port}/x"

        class Redirector(BaseHTTPRequestHandler):
            def do_GET(self):
                self.send_response(302)
                self.send_header("Location", target_url)
                self.end_headers()

            def log_message(self, *a):
                pass

        origin = HTTPServer(("127.0.0.1", 0), Redirector)
        for s in (target, origin):
            threading.Thread(target=s.serve_forever, daemon=True).start()
            self.addCleanup(s.server_close)
            self.addCleanup(s.shutdown)
        with mock.patch.object(sk, "_ALLOWED_SCHEMES", ("http", "https"), create=True):
            body = sk._get(f"http://127.0.0.1:{origin.server_port}/start", "SECRET")
        self.assertEqual(body, b"ok")
        self.assertIsNone(seen["auth"])


if __name__ == "__main__":
    unittest.main()
