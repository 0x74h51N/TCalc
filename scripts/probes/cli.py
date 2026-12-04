#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Typed command registry and lazy CLI dispatch for scripts/probe."""

from __future__ import annotations

import argparse
import sys
from collections.abc import Sequence
from dataclasses import dataclass
from typing import assert_never

import calc_native

from probes.options import (
    READS_CASES,
    OptionKey,
    Options,
    add_arguments,
    options_from,
    validate_input_options,
)
from probes.rows import CommandName, ProbeError
from probes.src_select import EXIT_USAGE
from tcalc.core.ops import Operation

PROG = "scripts/probe"


@dataclass(frozen=True)
class Command:
    name: CommandName
    help: str
    example: str
    # the OptionKeys it reads; a flag of any other is rejected
    reads: frozenset[OptionKey]
    inputs_help: str | None = None
    inputs_metavar: str | None = None


COMMANDS: tuple[Command, ...] = (
    Command(
        CommandName.EVAL,
        "a case through the whole Python path: editor text, value, display, written text, round trip",
        'scripts/probe eval "1/3" "(2) root (3)"',
        READS_CASES | {OptionKey.UNIT, OptionKey.ONLY, OptionKey.VS},
    ),
    Command(
        CommandName.LAYERS,
        "a case on each layer: tokens, RPN, render tree, binding, the last op alone, format",
        'scripts/probe layers "2π" "(8)⌄(3)" --unit rad',
        READS_CASES | {OptionKey.UNIT, OptionKey.ONLY, OptionKey.VS},
    ),
    Command(
        CommandName.EDITOR,
        "a text in the app's editor, then --step keys: the widget tree and the cursor after each",
        'scripts/probe editor "\\frac{1}{2}" --step left --step text:7 --png e.png',
        READS_CASES | {OptionKey.STEPS, OptionKey.THEME, OptionKey.PNG},
    ),
    Command(
        CommandName.RENDER,
        "a text rendered read-only as the result line renders it: the widget tree and the renderer's log",
        'scripts/probe render "\\root{8}{3}"',
        READS_CASES | {OptionKey.THEME, OptionKey.PNG},
    ),
    Command(
        CommandName.PAINT,
        "the painter's boxes for a text, as a history item paints it: class, x y w h above below",
        'scripts/probe paint "\\frac{1}{2}" --png p.png',
        READS_CASES | {OptionKey.THEME, OptionKey.PNG},
    ),
    Command(
        CommandName.SHOT,
        "the whole window with a text typed in: what the editor and the result line show, and a PNG",
        'scripts/probe shot "1/3" --size 800x600 --theme light --png w.png',
        READS_CASES | {OptionKey.THEME, OptionKey.SIZE, OptionKey.PNG},
    ),
    Command(
        CommandName.GRADE,
        "grade a probe table against --expected, or compare two runs of it across all layers",
        "scripts/probe grade old.txt new.txt",
        frozenset(
            {OptionKey.INPUTS, OptionKey.EXPECTED, OptionKey.DIGITS, OptionKey.UNIT, OptionKey.SRC}
        ),
        inputs_help="one table to grade (with --expected) or two tables to compare; - reads stdin",
        inputs_metavar="FILE",
    ),
    Command(
        CommandName.REF,
        "standalone python-flint reference value and nearest double for raw Python/flint expressions",
        'scripts/probe ref "fmpq(1, 3)" "exp(70)" --digits 30',
        READS_CASES | {OptionKey.DIGITS, OptionKey.UNIT, OptionKey.GOT},
        inputs_help="raw Python/python-flint expressions (e.g. fmpq(1, 3), exp(70)); - reads stdin",
        inputs_metavar="EXPR",
    ),
)


def _dispatch(name: CommandName, options: Options) -> int:
    """Import and run only the selected command, avoiding PySide6/pytest cost on non-UI runs."""
    match name:
        case CommandName.EVAL:
            from probes import eval_cmd

            return eval_cmd.run(options)
        case CommandName.LAYERS:
            from probes import layers

            return layers.run(options)
        case CommandName.EDITOR:
            from probes import editor

            return editor.run(options)
        case CommandName.RENDER:
            from probes import render

            return render.run(options)
        case CommandName.PAINT:
            from probes import paint

            return paint.run(options)
        case CommandName.SHOT:
            from probes import shot

            return shot.run(options)
        case CommandName.GRADE:
            from probes import grade_cmd

            return grade_cmd.run(options)
        case CommandName.REF:
            from probes import ref_cmd

            return ref_cmd.run(options)
        case _:
            assert_never(name)


def _aliases() -> str:
    """The ASCII names the tokenizer reads for each op, excluding pow=^ (not an infix alias)."""
    pairs = {
        f"{alias}={op.symbol}"
        for op in Operation
        if op is not Operation.POW
        for alias in op.aliases
        if alias.isalpha()
    }
    return "ASCII aliases the tokenizer reads: " + " ".join(sorted(pairs))


def _call_forms() -> str:
    """Multi-argument ops must be written as calls, derived from calc_native.op_table()."""
    binary = sorted(spec.symbol for spec in calc_native.op_table() if spec.call_arity == 2)
    variadic = sorted(spec.symbol for spec in calc_native.op_table() if spec.is_variadic)
    return (
        "Call-form ops: "
        + ", ".join(f"{name}(a,b)" for name in binary)
        + "; variadic: "
        + ", ".join(f"{name}(a,b,...)" for name in variadic)
    )


def _epilog() -> str:
    return "\n".join(
        [
            _aliases(),
            _call_forms(),
            "Run 'scripts/probe COMMAND --help' for examples and options; --src DIR works before or after COMMAND.",
        ]
    )


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog=PROG,
        usage=f"{PROG} [--src DIR] COMMAND [INPUT...] [options]",
        epilog=_epilog(),
        formatter_class=argparse.RawDescriptionHelpFormatter,
        allow_abbrev=False,
    )
    commands = parser.add_subparsers(dest="command", title="commands", metavar="COMMAND")
    for command in COMMANDS:
        one = commands.add_parser(
            str(command.name),
            help=command.help,
            description=command.help,
            epilog=f"e.g. {command.example}",
            allow_abbrev=False,
        )
        add_arguments(
            one,
            command.reads,
            inputs_help=command.inputs_help,
            inputs_metavar=command.inputs_metavar,
        )
    return parser


def run_cli(argv: Sequence[str]) -> int:
    parser = _parser()
    namespace = parser.parse_args(argv)
    raw_name: str | None = namespace.command
    if raw_name is None:
        parser.print_help()
        return 0
    command_name = CommandName(raw_name)
    options = options_from(namespace)
    try:
        if options.test is not None and options.field is None:
            from probes.testcase import collect, rows_text

            validate_input_options(options)
            print(rows_text(collect(options.test, options.keyword)))
            return 0
        return _dispatch(command_name, options)
    except ProbeError as error:
        print(f"probe: {error}", file=sys.stderr)
        return EXIT_USAGE
