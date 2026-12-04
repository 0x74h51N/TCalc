#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Shared --vs two-build runner and value-row emission for eval and layers."""

from __future__ import annotations

import os
import subprocess
import sys
from collections.abc import Sequence
from pathlib import Path

import calc_native

from probes.options import OPTION_SPECS, STDIN, Flag, Input, OptionKey, Options
from probes.rows import (
    VALUE_LAYERS,
    CommandName,
    Layer,
    ProbeError,
    Row,
    filter_layer,
    format_rows,
    parse_rows,
)
from probes.src_select import SRC_FLAG, SrcError, validate_src

SCRIPTS_DIR = Path(__file__).resolve().parents[1]
_PROBE_ERR_PREFIX = "probe: "


def _flag_name(key: OptionKey) -> str:
    spec = OPTION_SPECS[key]
    if not isinstance(spec, Flag):
        raise ProbeError(f"option {key} is not a flag")
    return spec.flag


def validate_vs(vs_dir: Path) -> Path:
    """Validate --vs DIR up front, converting SrcError into ProbeError for clean CLI reporting."""
    try:
        return validate_src(vs_dir, flag=_flag_name(OptionKey.VS))
    except SrcError as error:
        raise ProbeError(str(error)) from error


def attach_value_beside(rows: Sequence[Row], one: Input) -> list[Row]:
    """Attach --test sibling columns to VALUE_LAYERS rows of one input."""
    if not one.beside:
        return list(rows)
    return [row.with_extra(*one.beside) if row.layer in VALUE_LAYERS else row for row in rows]


def run_vs(
    command: CommandName,
    input_texts: Sequence[str],
    unit: calc_native.AngleUnit,
    only: Layer | None,
    vs_dir: Path,
    new_rows: Sequence[Row],
) -> str:
    """Run command against vs_dir in an isolated child process and compare against new_rows."""
    from probes.grade import compare

    use_stdin = STDIN in input_texts and all(
        text.strip() and "\n" not in text for text in input_texts
    )
    tail = [STDIN] if use_stdin else ["--", *input_texts]
    cmd = [
        sys.executable,
        "-m",
        "probes",
        str(command),
        SRC_FLAG,
        str(vs_dir),
        _flag_name(OptionKey.UNIT),
        unit.name,
        *((_flag_name(OptionKey.ONLY), str(only)) if only is not None else ()),
        *tail,
    ]
    env = dict(os.environ)
    existing = env.get("PYTHONPATH", "")
    env["PYTHONPATH"] = f"{SCRIPTS_DIR}{os.pathsep}{existing}" if existing else str(SCRIPTS_DIR)
    if use_stdin:
        proc = subprocess.run(
            cmd,
            input="\n".join(input_texts) + "\n",
            capture_output=True,
            text=True,
            env=env,
            check=False,
        )
    else:
        proc = subprocess.run(
            cmd,
            stdin=subprocess.DEVNULL,
            capture_output=True,
            text=True,
            env=env,
            check=False,
        )
    if proc.returncode != 0:
        detail = proc.stderr.strip().removeprefix(_PROBE_ERR_PREFIX)
        raise ProbeError(detail or f"--vs child exited with code {proc.returncode}")
    old_rows = parse_rows(proc.stdout)
    return compare(old_rows, new_rows)


def emit_or_vs(
    command: CommandName,
    inputs: Sequence[Input],
    options: Options,
    vs_dir: Path | None,
    raw_rows: Sequence[Row],
) -> int:
    """Filter rows by --only, then either diff against --vs DIR or print the formatted table."""
    rows = filter_layer(raw_rows, options.only)
    if vs_dir is not None:
        print(
            run_vs(command, [one.text for one in inputs], options.unit, options.only, vs_dir, rows)
        )
    else:
        print(format_rows(rows), end="")
    return 0
