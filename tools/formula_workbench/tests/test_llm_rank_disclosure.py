#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""The LLM ranking helper says what leaves the machine, in --help and in the README (3D_E-1301).

Run: python3 -I tools/formula_workbench/tests/test_llm_rank_disclosure.py
"""
import pathlib
import subprocess
import sys
import unittest

WB = pathlib.Path(__file__).resolve().parents[1]
TERMS = ("api.anthropic.com", "column names", "first 10 rows", "summary statistics")


class Disclosure(unittest.TestCase):
    def test_help_names_what_is_uploaded(self):
        out = subprocess.run([sys.executable, "-I", str(WB / "scripts" / "llm_rank.py"), "--help"],
                             capture_output=True, text=True, check=True).stdout
        flat = " ".join(out.split())
        for term in TERMS:
            self.assertIn(term, flat)

    def test_readme_names_what_is_uploaded(self):
        flat = " ".join((WB / "README.md").read_text(encoding="utf-8").split())
        for term in TERMS:
            self.assertIn(term, flat)


if __name__ == "__main__":
    unittest.main()
