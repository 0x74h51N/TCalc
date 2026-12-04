#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""The options every probe command shares, declared once with typed keys and specs."""

from __future__ import annotations

import argparse
import sys
from collections.abc import Callable, Mapping, Sequence
from dataclasses import dataclass
from enum import StrEnum
from pathlib import Path

import calc_native

from probes.defs import parse_defs, substitute
from probes.rows import DEFAULT_DIGITS, ExtraCell, Layer, ProbeError, angle_unit
from probes.src_select import SRC_FLAG
from tcalc.app_state import START_ANGLE_UNIT

STDIN = "-"
SIZE_SEPARATOR = "x"
UNITS = calc_native.AngleUnit.__members__


class OptionKey(StrEnum):
    """Typed identifiers for every field on Options (no bare string field names)."""

    INPUTS = "inputs"
    DEFINE = "define"
    DEFS = "defs"
    TEST = "test"
    KEYWORD = "keyword"
    FIELD = "field"
    STEPS = "steps"
    THEME = "theme"
    SIZE = "size"
    PNG = "png"
    DIGITS = "digits"
    UNIT = "unit"
    GOT = "got"
    EXPECTED = "expected"
    ONLY = "only"
    VS = "vs"
    SRC = "src"


@dataclass(frozen=True)
class WindowSize:
    """Validated positive window dimensions for --size WxH."""

    width: int
    height: int


@dataclass(frozen=True)
class Positional:
    """The cases, given as positional arguments."""

    help: str
    metavar: str


@dataclass(frozen=True)
class Flag:
    """Strictly typed CLI flag specification with zero # type: ignore."""

    flag: str
    help: str
    metavar: str
    parser: Callable[[str], object] = str
    default: object = None
    repeated: bool = False


def _angle_unit(text: str) -> calc_native.AngleUnit:
    try:
        return angle_unit(text.upper())
    except ProbeError as error:
        raise argparse.ArgumentTypeError(str(error)) from error


def _digits(text: str) -> int:
    if not (text.isascii() and text.isdigit()) or int(text) == 0:
        raise argparse.ArgumentTypeError(f"{text!r} is not a positive number of digits")
    return int(text)


def _layer_arg(text: str) -> Layer:
    try:
        return Layer(text)
    except ValueError as error:
        valid = ", ".join(str(layer) for layer in Layer)
        raise argparse.ArgumentTypeError(f"no layer {text!r}; valid layers: {valid}") from error


def parse_window_size(text: str) -> WindowSize:
    width_text, separator, height_text = text.partition(SIZE_SEPARATOR)
    if not (
        separator
        and width_text.isascii()
        and width_text.isdigit()
        and height_text.isascii()
        and height_text.isdigit()
    ):
        raise ProbeError(f"--size {text!r} is not WIDTHxHEIGHT, e.g. 800x600")
    width, height = int(width_text), int(height_text)
    if width <= 0 or height <= 0:
        raise ProbeError(f"--size {text!r} must have positive dimensions, e.g. 800x600")
    return WindowSize(width, height)


def _size_arg(text: str) -> WindowSize:
    try:
        return parse_window_size(text)
    except ProbeError as error:
        raise argparse.ArgumentTypeError(str(error)) from error


@dataclass(frozen=True)
class Options:
    inputs: tuple[str, ...] = ()
    define: tuple[str, ...] = ()
    defs: Path | None = None
    test: str | None = None
    keyword: str | None = None
    field: str | None = None
    steps: tuple[str, ...] = ()
    theme: str | None = None
    size: WindowSize | None = None
    png: Path | None = None
    digits: int = DEFAULT_DIGITS
    unit: calc_native.AngleUnit = START_ANGLE_UNIT
    got: str | None = None
    expected: str | None = None
    only: Layer | None = None
    vs: Path | None = None
    src: Path | None = None


OPTION_SPECS: Mapping[OptionKey, Positional | Flag] = {
    OptionKey.INPUTS: Positional(
        f"the cases; {STDIN} reads one per line from stdin; put -- before a case that starts with -",
        "INPUT",
    ),
    OptionKey.DEFINE: Flag(
        "--def", "name a value, used in an input as @NAME", "NAME=EXPR", repeated=True
    ),
    OptionKey.DEFS: Flag("--defs", "a file of NAME=EXPR lines", "FILE", parser=Path),
    OptionKey.TEST: Flag(
        "--test",
        "take the cases from a test's parametrized rows, by pytest node id or file",
        "NODEID",
    ),
    OptionKey.KEYWORD: Flag("-k", "the rows of --test that pytest's -k selects", "EXPR"),
    OptionKey.FIELD: Flag(
        "--field",
        "the param of each --test row that is the input, or its attribute (case.expr); "
        "without it the rows are listed and nothing runs",
        "PATH",
    ),
    OptionKey.STEPS: Flag(
        "--step",
        "a key after the text, in order: left right up down bs key:NAME text:TEXT",
        "STEP",
        repeated=True,
    ),
    OptionKey.THEME: Flag("--theme", "the theme, by name (default: the app's)", "NAME"),
    OptionKey.SIZE: Flag("--size", "the window size (default: the app's)", "WxH", parser=_size_arg),
    OptionKey.PNG: Flag(
        "--png", "save a picture of the last input's widget or window", "FILE", parser=Path
    ),
    OptionKey.DIGITS: Flag(
        "--digits",
        f"working digits python-flint computes to directly (default {DEFAULT_DIGITS})",
        "N",
        parser=_digits,
        default=DEFAULT_DIGITS,
    ),
    OptionKey.UNIT: Flag(
        "--unit",
        f"the angle unit trig ops read: {', '.join(UNITS)} (default {START_ANGLE_UNIT.name})",
        "UNIT",
        parser=_angle_unit,
        default=START_ANGLE_UNIT,
    ),
    OptionKey.GOT: Flag(
        "--got",
        "measure one TCalc value against the reference (bare value or dbl:/big:/cx:/bigcx:/rat:/int: prefix)",
        "VALUE",
    ),
    OptionKey.EXPECTED: Flag(
        "--expected",
        "raw Python/python-flint reference expression to grade value rows against",
        "EXPR",
    ),
    OptionKey.ONLY: Flag(
        "--only",
        "emit only rows of this layer (e.g. eval, binding, apply, rpn, display)",
        "LAYER",
        parser=_layer_arg,
    ),
    OptionKey.VS: Flag(
        "--vs",
        "compare this build against another build's src/ directory in one command",
        "DIR",
        parser=Path,
    ),
    OptionKey.SRC: Flag(
        SRC_FLAG,
        "load tcalc and calc_native from another build's src/ directory (before or after COMMAND)",
        "DIR",
        parser=Path,
    ),
}

# the fields every command that reads cases takes
READS_CASES: frozenset[OptionKey] = frozenset(
    {
        OptionKey.INPUTS,
        OptionKey.DEFINE,
        OptionKey.DEFS,
        OptionKey.TEST,
        OptionKey.KEYWORD,
        OptionKey.FIELD,
        OptionKey.SRC,
    }
)


def _add_flag(parser: argparse.ArgumentParser, key: OptionKey, flag: Flag) -> None:
    dest = str(key)
    if flag.repeated:
        parser.add_argument(
            flag.flag,
            dest=dest,
            action="append",
            type=flag.parser,
            default=[],
            help=flag.help,
            metavar=flag.metavar,
        )
        return
    parser.add_argument(
        flag.flag,
        dest=dest,
        type=flag.parser,
        default=flag.default,
        help=flag.help,
        metavar=flag.metavar,
    )


def add_arguments(
    parser: argparse.ArgumentParser,
    reads: frozenset[OptionKey],
    *,
    inputs_help: str | None = None,
    inputs_metavar: str | None = None,
) -> None:
    """An argument for each OptionKey the command reads; argparse rejects the others."""
    for key, spec in OPTION_SPECS.items():
        if isinstance(spec, Positional):
            if key in reads:
                parser.add_argument(
                    str(key),
                    nargs="*",
                    help=inputs_help or spec.help,
                    metavar=inputs_metavar or spec.metavar,
                )
            else:
                parser.set_defaults(**{str(key): []})
            continue
        if key in reads:
            _add_flag(parser, key, spec)
        else:
            parser.set_defaults(**{str(key): [] if spec.repeated else spec.default})


def options_from(namespace: argparse.Namespace) -> Options:
    """Read an argparse Namespace into a strongly typed, immutable Options instance."""
    return Options(
        inputs=tuple(namespace.inputs),
        define=tuple(namespace.define),
        defs=namespace.defs,
        test=namespace.test,
        keyword=namespace.keyword,
        field=namespace.field,
        steps=tuple(namespace.steps),
        theme=namespace.theme,
        size=namespace.size,
        png=namespace.png,
        digits=namespace.digits,
        unit=namespace.unit,
        got=namespace.got,
        expected=namespace.expected,
        only=namespace.only,
        vs=namespace.vs,
        src=namespace.src,
    )


def read_file(path: Path) -> str:
    """A file the command line names; an unreadable or non-UTF-8 file is a probe error."""
    try:
        return path.read_text(encoding="utf-8")
    except OSError as error:
        raise ProbeError(f"cannot read {path}: {error.strerror}") from error
    except UnicodeDecodeError as error:
        raise ProbeError(f"cannot decode {path} as UTF-8: {error.reason}") from error


def check_single_stdin(items: Sequence[str]) -> None:
    if items.count(STDIN) > 1:
        raise ProbeError(f"{STDIN!r} (stdin) may appear at most once")


def _stdin_lines() -> list[str]:
    return [line for line in sys.stdin.read().splitlines() if line.strip()]


def _raw_inputs(inputs: tuple[str, ...]) -> list[str]:
    check_single_stdin(inputs)
    return [line for item in inputs for line in (_stdin_lines() if item == STDIN else [item])]


@dataclass(frozen=True)
class Input:
    """One case ready for a command, with the test row's other params when it came from --test."""

    text: str
    beside: tuple[ExtraCell, ...] = ()


def _test_inputs(test: str, options: Options) -> list[Input]:
    from probes.testcase import beside, collect
    from probes.testcase import field as row_field

    path = options.field
    if path is None:
        raise ProbeError("--test requires --field PATH")
    return [
        Input(row_field(row, path), beside(row, path)) for row in collect(test, options.keyword)
    ]


def _typed_inputs(options: Options, grouped: bool) -> list[Input]:
    file_lines = read_file(options.defs).splitlines() if options.defs is not None else []
    # CLI --def overrides --defs FILE when both define the same name
    defs = parse_defs([*file_lines, *options.define])
    return [Input(substitute(text, defs, grouped)) for text in _raw_inputs(options.inputs)]


def validate_input_options(options: Options) -> None:
    """Reject conflicting --test, positional, -k and --field combinations before running."""
    if options.test is not None:
        if options.inputs:
            raise ProbeError("cannot combine --test with positional inputs")
        return
    if options.keyword is not None:
        raise ProbeError("-k requires --test")
    if options.field is not None:
        raise ProbeError("--field requires --test")


def read_inputs(options: Options, *, grouped: bool = True) -> list[Input]:
    """The inputs of a run: from --test, or from the command line and stdin with @NAME substituted."""
    validate_input_options(options)
    result = (
        _test_inputs(options.test, options)
        if options.test is not None
        else _typed_inputs(options, grouped)
    )
    if not result:
        raise ProbeError("no input: give INPUT..., - for stdin, or --test NODEID --field PATH")
    return result
