#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""The Python drivers read the rows of a CSV that the Workbench reads (3D_E-1300).

Run: python3 -I tools/formula_workbench/tests/test_dataset_csv.py
"""
import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "scripts"))
from dataset_csv import load_csv  # noqa: E402


class LoadCsv(unittest.TestCase):
    def load(self, text):
        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder) / "data.csv"
            path.write_text(text, encoding="utf-8")
            return load_csv(path)

    def test_header_names_are_trimmed(self):
        self.assertEqual(self.load("x , y\n1,2\n"), (["x", "y"], [[1.0, 2.0]]))

    def test_a_byte_order_mark_is_no_part_of_the_first_name(self):
        mark = "\N{ZERO WIDTH NO-BREAK SPACE}"
        self.assertEqual(self.load(mark + "x,y\n1,2\n"), (["x", "y"], [[1.0, 2.0]]))

    def test_a_short_row_is_skipped_and_extra_cells_are_left_out(self):
        self.assertEqual(self.load("x,y\n1\n1,2,3\n\n")[1], [[1.0, 2.0]])

    def test_a_cell_that_is_not_a_finite_number_drops_its_row(self):
        text = "x,y\nnan,1\n1,inf\n1.5abc,1\n1e50,1\n1_0,1\n,1\n1e-46,3.40282347e38\n"
        self.assertEqual(self.load(text)[1], [[1e-46, 3.40282347e38]])

    def test_an_empty_file_has_no_columns(self):
        self.assertEqual(self.load(""), ([], []))


if __name__ == "__main__":
    unittest.main()
