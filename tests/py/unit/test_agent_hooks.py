#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path

import pytest
from pytest import param

REPO_ROOT = Path(__file__).resolve().parents[3]
CHECK_SCRIPT = REPO_ROOT / ".agents" / "hooks" / "check.py"
RULES_DIR = REPO_ROOT / ".agents" / "hooks" / "rules"


def _load_check_module():
    spec = importlib.util.spec_from_file_location("agent_hooks_check", CHECK_SCRIPT)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


@pytest.fixture(scope="module")
def check_mod():
    return _load_check_module()


@pytest.fixture(scope="module")
def repo_rules(check_mod):
    return check_mod.load_rules(RULES_DIR)


def test_all_repo_rules_load(repo_rules):
    assert len(repo_rules) == 24


@dataclass(frozen=True, slots=True)
class BashCase:
    command: str
    decision: str
    rule_name: str | None


EM_DASH = "\u2014"
SESSION_URL = "conversation" + "://5b42cabd-a5c9-4d41-8321-2bf5f03bade6"


# BashCase(command, expected decision, expected rule name or None)
@pytest.mark.parametrize(
    "case",
    [
        param(BashCase("make cpp-tidy-diff", "deny", "block-clang-tidy"), id="block-clang-tidy"),
        param(
            BashCase(f"git commit -m 'a {EM_DASH} b'", "deny", "block-em-dash-github"),
            id="block-em-dash-github",
        ),
        param(BashCase("git add -A", "deny", "block-git-add-all"), id="block-git-add-all"),
        param(BashCase("git add AGENTS.md", "allow", None), id="allow-git-add-by-name"),
        param(
            BashCase("git reset --hard HEAD", "deny", "block-history-rewrite"),
            id="block-history-rewrite",
        ),
        param(
            BashCase("git commit --no-verify -m 'x'", "deny", "block-no-verify"),
            id="block-no-verify",
        ),
        param(
            BashCase(f"git commit -m '{SESSION_URL}'", "deny", "block-session-link-github"),
            id="block-session-link-github",
        ),
        param(
            BashCase(
                "gh pr create --milestone m1 --label type:bug --body 'foo/bar#42'",
                "force_ask",
                "warn-external-issue-ref",
            ),
            id="warn-external-issue-ref",
        ),
        param(
            BashCase("git commit -m 'chore: clean'", "force_ask", "warn-git-commit"),
            id="warn-git-commit",
        ),
        param(
            BashCase("git restore AGENTS.md", "force_ask", "warn-git-discard"),
            id="warn-git-discard",
        ),
        param(
            BashCase("git stash push", "force_ask", "warn-git-discard"),
            id="warn-git-discard-stash-push",
        ),
        param(
            BashCase("git stash list", "allow", None),
            id="allow-git-stash-list",
        ),
        param(
            BashCase("git stash show --stat stash@{0}", "allow", None),
            id="allow-git-stash-show",
        ),
        param(
            BashCase("gh issue view 42", "force_ask", "warn-issue-view-comments"),
            id="warn-issue-view-comments",
        ),
        param(
            BashCase("gh issue view 42 --comments", "allow", None),
            id="allow-issue-view-with-comments",
        ),
        param(
            BashCase("gh pr create --title 'chore: x'", "force_ask", "warn-pr-create"),
            id="warn-pr-create",
        ),
        param(
            BashCase(
                "gh pr create --milestone v1 --label type:chore --title 'chore: x'",
                "allow",
                None,
            ),
            id="allow-pr-create-with-flags",
        ),
        param(BashCase("make py-test", "force_ask", "warn-pytest-all"), id="warn-pytest-all"),
        param(
            BashCase("pytest tests/py/unit/core/test_ops.py", "allow", None),
            id="allow-single-pytest-file",
        ),
        param(
            BashCase("git tag v1.0.0", "force_ask", "warn-release-action"),
            id="warn-release-action",
        ),
        param(
            BashCase(
                r"scripts/probe eval '\root{e}{3}'",
                "force_ask",
                "warn-latex-in-op-probe",
            ),
            id="warn-latex-in-op-probe",
        ),
        param(
            BashCase(r"scripts/probe eval '(e)⌄(3)'", "allow", None),
            id="allow-flat-op-in-probe",
        ),
        param(
            BashCase(
                "for a in 'e^{2}' 'e^{3}'; do scripts/probe eval \"$a\"; done",
                "force_ask",
                "warn-probe-loop",
            ),
            id="warn-probe-in-for-loop",
        ),
        param(
            BashCase(
                'while read x; do scripts/native_probe eval "$x"; done < cases.txt',
                "force_ask",
                "warn-probe-loop",
            ),
            id="warn-probe-in-while-loop",
        ),
        param(
            BashCase(
                "scripts/native_probe apply ${=a} --time 20001", "force_ask", "warn-probe-loop"
            ),
            id="warn-probe-word-split",
        ),
        param(
            BashCase("scripts/probe eval --unit RAD --only eval - < cases.txt", "allow", None),
            id="allow-probe-cases-on-stdin",
        ),
        param(
            BashCase(r"scripts/probe editor '\frac{1}{2}'", "allow", None),
            id="allow-latex-in-editor-probe",
        ),
    ],
)
def test_bash_rules(check_mod, repo_rules, case: BashCase):
    payload = {"toolCall": {"name": "run_command", "args": {"CommandLine": case.command}}}
    result = check_mod.evaluate(payload, repo_rules)
    assert result["decision"] == case.decision
    if case.rule_name is not None:
        assert f"[{case.rule_name}]" in result["reason"]


@dataclass(frozen=True, slots=True)
class FileCase:
    tool: str
    args: dict[str, object]
    decision: str
    rule_name: str | None


NOQA_MARKER = "# " + "noqa: F401"


# FileCase(tool, tool args, expected decision, expected rule name or None)
@pytest.mark.parametrize(
    "case",
    [
        param(
            FileCase(
                "write_file",
                {"Path": "/repo/docs/a.md", "Content": f"hello {EM_DASH} world"},
                "deny",
                "block-em-dash-file",
            ),
            id="block-em-dash-write",
        ),
        param(
            FileCase(
                "edit_file",
                {
                    "Path": "/repo/docs/a.md",
                    "Target": f"old {EM_DASH} text",
                    "Replacement": f"new {EM_DASH} text",
                },
                "allow",
                None,
            ),
            id="allow-existing-em-dash-edit",
        ),
        param(
            FileCase(
                "write_file",
                {"Path": "/repo/docs/a.md", "Content": SESSION_URL},
                "deny",
                "block-session-link-file",
            ),
            id="block-session-link-file",
        ),
        param(
            FileCase(
                "write_file",
                {"Path": "/repo/.agents/hooks/rules/custom.md", "Content": SESSION_URL},
                "allow",
                None,
            ),
            id="allow-session-link-inside-rules-dir",
        ),
        param(
            FileCase(
                "edit_file",
                {"Path": "/repo/stubs/calc_native.pyi", "Target": "a", "Replacement": "b"},
                "deny",
                "block-stub-edit",
            ),
            id="block-stub-edit",
        ),
        param(
            FileCase(
                "write_file",
                {"Path": "/repo/src/native/CMakeLists.txt", "Content": "message(FATAL_ERROR x)"},
                "force_ask",
                "warn-build-fatal-error",
            ),
            id="warn-build-fatal-error",
        ),
        param(
            FileCase(
                "write_file",
                {"Path": "/repo/src/tcalc/a.py", "Content": f"import os  {NOQA_MARKER}\n"},
                "force_ask",
                "warn-lint-suppress",
            ),
            id="warn-lint-suppress",
        ),
        param(
            FileCase(
                "write_file",
                {"Path": "/repo/docs/notes.md", "Content": "heading\n---\nbody\n"},
                "force_ask",
                "warn-md-horizontal-rule",
            ),
            id="warn-md-horizontal-rule",
        ),
        param(
            FileCase(
                "write_file",
                {"Path": "/repo/.agents/hooks/rules/x.md", "Content": "---\nname: x\n---\nbody\n"},
                "allow",
                None,
            ),
            id="allow-frontmatter-in-rules-dir",
        ),
        param(
            FileCase(
                "write_file",
                {"Path": "/repo/src/native/lib/calc/a.cpp", "Content": "int x = 42;\n"},
                "force_ask",
                "warn-native-magic-number",
            ),
            id="warn-native-magic-number",
        ),
        param(
            FileCase(
                "write_file",
                {"Path": "/repo/src/native/lib/calc/a.cpp", "Content": "constexpr int x = 42;\n"},
                "allow",
                None,
            ),
            id="allow-constexpr-in-native",
        ),
        param(
            FileCase(
                "edit_file",
                {
                    "Path": "/repo/src/native/lib/parser/pub/parser.hpp",
                    "Target": "a",
                    "Replacement": "b",
                },
                "force_ask",
                "warn-native-pub-helper",
            ),
            id="warn-native-pub-helper",
        ),
        param(
            FileCase(
                "edit_file",
                {
                    "Path": "/repo/docs/a.md",
                    "Edits": [
                        {"Target": "ok", "Replacement": "fine"},
                        {"Target": "clean", "Replacement": f"bad {EM_DASH} dash"},
                    ],
                },
                "deny",
                "block-em-dash-file",
            ),
            id="block-multi-edit-second-entry",
        ),
        param(
            FileCase(
                "edit_file",
                {
                    "Path": "/repo/tests/py/e2e/test_eval_e2e.py",
                    "Target": "old",
                    "Replacement": r'param(r"\root{e}{3}", 1.3956)',
                },
                "force_ask",
                "warn-latex-in-eval-tests",
            ),
            id="warn-latex-in-eval-tests",
        ),
        param(
            FileCase(
                "edit_file",
                {
                    "Path": "/repo/tests/py/e2e/test_eval_e2e.py",
                    "Target": "old",
                    "Replacement": 'param("(e)⌄(3)", 1.3956)',
                },
                "allow",
                None,
            ),
            id="allow-flat-op-in-eval-tests",
        ),
        param(
            FileCase(
                "edit_file",
                {
                    "Path": "/repo/tests/py/e2e/ui/test_expression.py",
                    "Target": "old",
                    "Replacement": r'param(r"\frac{1}{2}")',
                },
                "allow",
                None,
            ),
            id="allow-latex-in-editor-tests",
        ),
    ],
)
def test_file_rules(check_mod, repo_rules, case: FileCase):
    payload = {"toolCall": {"name": case.tool, "args": case.args}}
    result = check_mod.evaluate(payload, repo_rules)
    assert result["decision"] == case.decision
    if case.rule_name is not None:
        assert f"[{case.rule_name}]" in result["reason"]


def test_cli_stdin_stdout():
    payload = {"toolCall": {"name": "run_command", "args": {"CommandLine": "git add -A"}}}
    proc = subprocess.run(
        ["python3", "./hooks/check.py"],
        cwd=REPO_ROOT / ".agents",
        input=json.dumps(payload),
        text=True,
        capture_output=True,
        check=True,
    )
    result = json.loads(proc.stdout)
    assert result["decision"] == "deny"
    assert "[block-git-add-all]" in result["reason"]
