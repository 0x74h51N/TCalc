#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""scripts/probe entry point: apply --src before loading tcalc or calc_native, then dispatch."""

from __future__ import annotations

import sys
from collections.abc import Sequence
from pathlib import Path

from probes.src_select import EXIT_USAGE, SrcError, apply_src, has_help_flag, strip_src

REPO_SRC = Path(__file__).resolve().parents[2] / "src"


def main(argv: Sequence[str] | None = None) -> int:
    args = list(sys.argv[1:] if argv is None else argv)
    if not has_help_flag(args):
        try:
            apply_src(args, REPO_SRC)
        except SrcError as error:
            print(f"probe: {error}", file=sys.stderr)
            return EXIT_USAGE

    from probes.cli import run_cli

    return run_cli(strip_src(args))


if __name__ == "__main__":
    raise SystemExit(main())
