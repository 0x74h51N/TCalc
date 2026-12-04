#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""probe grade FILE [FILE]: grade one table against --expected, or compare two runs.

Examples:
  scripts/probe grade out.txt --expected "fmpq(1, 3)" --digits 80
  scripts/probe grade old.txt new.txt
  scripts/probe grade old.txt new.txt --expected "exp(70)" --digits 80
"""

from __future__ import annotations

import sys
from pathlib import Path

from probes.grade import compare, grade_rows
from probes.options import STDIN, Options, check_single_stdin, read_file
from probes.rows import ProbeError, format_rows, parse_rows

MAX_FILES = 2


def _table(source: str) -> str:
    return sys.stdin.read() if source == STDIN else read_file(Path(source))


def run(options: Options) -> int:
    if not 1 <= len(options.inputs) <= MAX_FILES:
        raise ProbeError(
            f"grade takes one table to grade or two to compare, got {len(options.inputs)}"
        )
    check_single_stdin(options.inputs)
    tables = [parse_rows(_table(source)) for source in options.inputs]
    if len(tables) == 1:
        if options.expected is None:
            raise ProbeError("grading one table requires --expected EXPR")
        graded = grade_rows(tables[0], options.expected, options.unit, options.digits)
        print(format_rows(graded), end="")
    else:
        print(
            compare(
                tables[0],
                tables[1],
                expected_expr=options.expected,
                unit=options.unit,
                digits=options.digits,
            )
        )
    return 0
