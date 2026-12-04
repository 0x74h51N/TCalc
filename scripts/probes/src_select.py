#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Select and validate an alternate --src directory before tcalc or calc_native is imported.

Pure stdlib so __main__.py can apply --src before any probe module imports calc_native or tcalc.
"""

from __future__ import annotations

import importlib.machinery
import sys
from collections.abc import Sequence
from pathlib import Path

SRC_FLAG = "--src"
SRC_PREFIX = f"{SRC_FLAG}="
HELP_FLAGS = frozenset({"-h", "--help"})
NATIVE_MODULE = "calc_native"
PACKAGE_DIR = "tcalc"
EXIT_USAGE = 2


class SrcError(Exception):
    """An unusable --src directory, reported by the CLI with EXIT_USAGE."""


def has_help_flag(argv: Sequence[str]) -> bool:
    """Whether -h or --help appears before --, so --src validation should not block help."""
    for token in argv:
        if token == "--":
            return False
        if token in HELP_FLAGS:
            return True
    return False


def _scan_src(argv: Sequence[str]) -> tuple[str | None, list[str]]:
    """Single-pass scan of complete --src DIR / --src=DIR flags before --.

    Leaves a dangling --src (at end of argv, or followed by -h/--help/--) untouched so
    argparse reports the missing argument error consistently.
    """
    found: str | None = None
    cleaned: list[str] = []
    index = 0
    while index < len(argv):
        token = argv[index]
        if token == "--":
            cleaned.extend(argv[index:])
            break
        if token == SRC_FLAG:
            if (
                index + 1 < len(argv)
                and argv[index + 1] not in HELP_FLAGS
                and argv[index + 1] != "--"
            ):
                found = argv[index + 1]
                index += 2
                continue
        elif token.startswith(SRC_PREFIX):
            found = token.removeprefix(SRC_PREFIX)
            index += 1
            continue
        cleaned.append(token)
        index += 1
    return found, cleaned


def extract_src(argv: Sequence[str]) -> str | None:
    """Read the last complete --src DIR (or --src=DIR) before --, or None when absent."""
    found, _ = _scan_src(argv)
    return found


def strip_src(argv: Sequence[str]) -> list[str]:
    """Remove complete --src DIR / --src=DIR flags before -- so pre-command --src works."""
    _, cleaned = _scan_src(argv)
    return cleaned


def _has_compatible_native(directory: Path) -> bool:
    return any(
        (directory / f"{NATIVE_MODULE}{suffix}").is_file()
        for suffix in importlib.machinery.EXTENSION_SUFFIXES
    )


def _has_tcalc_package(directory: Path) -> bool:
    return (directory / PACKAGE_DIR / "__init__.py").is_file()


def validate_src(raw: str | Path, *, flag: str = SRC_FLAG) -> Path:
    """Require an existing directory holding both a compatible calc_native module and tcalc package."""
    if isinstance(raw, str) and not raw.strip():
        raise SrcError(f"{flag} is empty: {raw!r}")
    path = Path(raw)
    if not path.is_dir():
        raise SrcError(f"{flag} is not a directory: {raw}")
    resolved = path.resolve()
    if not _has_compatible_native(resolved):
        raise SrcError(f"no compatible {NATIVE_MODULE} module in {flag}: {resolved}")
    if not _has_tcalc_package(resolved):
        raise SrcError(f"no {PACKAGE_DIR} package in {flag}: {resolved}")
    return resolved


def _holds_tcalc_or_native(entry: str, default_resolved: Path) -> bool:
    if not entry:
        return False
    resolved = Path(entry).resolve()
    return (
        resolved == default_resolved
        or _has_compatible_native(resolved)
        or _has_tcalc_package(resolved)
    )


def _loaded_src(module_name: str) -> Path | None:
    module = sys.modules.get(module_name)
    if module is None or module.__file__ is None:
        return None
    resolved = Path(module.__file__).resolve()
    return resolved.parent.parent if module_name == PACKAGE_DIR else resolved.parent


def apply_src(argv: Sequence[str], default_src: Path) -> Path | None:
    """Validate --src and place it ahead of (and in place of) any existing tcalc/calc_native paths."""
    raw = extract_src(argv)
    if raw is None:
        return None
    resolved = validate_src(raw)
    for name in (NATIVE_MODULE, PACKAGE_DIR):
        loaded = _loaded_src(name)
        if loaded is not None and loaded != resolved:
            raise SrcError(
                f"{SRC_FLAG} {resolved} cannot override already-loaded {name} from {loaded}"
            )
    default_resolved = default_src.resolve()
    sys.path[:] = [
        str(resolved),
        *(entry for entry in sys.path if not _holds_tcalc_or_native(entry, default_resolved)),
    ]
    return resolved
