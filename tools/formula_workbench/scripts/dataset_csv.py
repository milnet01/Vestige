# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Reads a data set CSV by the same row rules as the Workbench's own reader
(loadCsvDataset in benchmark.cpp), so a driver sees the rows the window does.
"""

from __future__ import annotations

import csv
from pathlib import Path

# From here on the nearest C++ float is infinity.
_FLOAT_OVERFLOW = 3.4028235677973366e38


def _finite_float(cell: str) -> float:
    """The cell as a number a C++ float can hold; ValueError when it is not one."""
    value = float(cell)
    if "_" in cell or not abs(value) < _FLOAT_OVERFLOW:
        raise ValueError(cell)
    return value


def load_csv(path: Path) -> tuple[list[str], list[list[float]]]:
    """Return (headers, rows). The last header's column is the observed value.

    A row with a cell that is not a finite number, or with fewer cells than
    the header, is skipped. Cells past the header's columns are left out.
    """
    # utf-8-sig drops the byte-order mark a spreadsheet may write first.
    with path.open(newline="", encoding="utf-8-sig") as f:
        reader = csv.reader(f)
        headers = [name.strip() for name in next(reader, [])]
        rows: list[list[float]] = []
        for row in reader:
            try:
                values = [_finite_float(cell) for cell in row]
            except ValueError:
                continue
            if row and len(values) >= len(headers):
                rows.append(values[:len(headers)])
    return headers, rows
