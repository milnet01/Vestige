#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""The PySR driver's JSON is valid when an equation's loss or score is not finite (3D_E-1709).

Runs the driver with a stand-in for the pysr module, which a build machine lacks.
Run: python3 -I tools/formula_workbench/tests/test_pysr_driver.py
"""
import contextlib
import io
import json
import pathlib
import sys
import tempfile
import types
import unittest
from unittest import mock

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "scripts"))
import pysr_driver  # noqa: E402

ROWS = [
    {"complexity": 1, "loss": float("inf"), "score": float("nan"), "equation": "log(x)"},
    {"complexity": 3, "loss": 0.5, "score": 1.25, "equation": "x * 2.0"},
]


class FakeRegressor:
    """Has the two members the driver uses: fit() and the equations_ table."""

    equations_ = types.SimpleNamespace(iterrows=lambda: enumerate(ROWS))

    def __init__(self, **options):
        pass

    def fit(self, inputs, observed, variable_names):
        pass


def refuse_constant(name):
    raise ValueError(f"{name} is not JSON")


class DriverJson(unittest.TestCase):
    def test_a_number_that_is_not_finite_is_null(self):
        fake = types.SimpleNamespace(PySRRegressor=FakeRegressor)
        out = io.StringIO()
        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder) / "data.csv"
            path.write_text("x,y\n1,2\n2,4\n3,6\n", encoding="utf-8")
            with mock.patch.dict(sys.modules, {"pysr": fake}), \
                    mock.patch.object(sys, "argv", ["pysr_driver.py", str(path)]), \
                    contextlib.redirect_stdout(out):
                self.assertEqual(pysr_driver.main(), 0)
        payload = out.getvalue().split("```json")[1].split("```")[0]
        equations = json.loads(payload, parse_constant=refuse_constant)["equations"]
        self.assertEqual([(e["loss"], e["score"]) for e in equations], [(None, None), (0.5, 1.25)])


if __name__ == "__main__":
    unittest.main()
