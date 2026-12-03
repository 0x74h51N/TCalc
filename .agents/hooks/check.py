#!/usr/bin/env python3
"""PreToolUse hook runner for declarative rules under .agents/hooks/rules/."""

from __future__ import annotations

import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Literal

type Event = Literal["bash", "file"]
type Action = Literal["block", "warn"]
type FieldName = Literal["command", "file_path", "content", "old_text"]

RULES_DIR = Path(__file__).resolve().parent / "rules"


@dataclass(frozen=True)
class Condition:
    field: FieldName
    pattern: re.Pattern[str]


@dataclass(frozen=True)
class Rule:
    name: str
    enabled: bool
    event: Event
    action: Action
    conditions: tuple[Condition, ...]
    message: str


def _unquote(value: str) -> str:
    value = value.strip()
    if len(value) >= 2 and value[0] == "'" and value[-1] == "'":
        return value[1:-1].replace("''", "'")
    if len(value) >= 2 and value[0] == '"' and value[-1] == '"':
        return value[1:-1]
    return value


def _as_event(raw: str) -> Event:
    if raw == "bash":
        return "bash"
    if raw == "file":
        return "file"
    raise ValueError(f"unknown hook event: {raw!r}")


def _as_action(raw: str) -> Action:
    if raw == "block":
        return "block"
    if raw == "warn":
        return "warn"
    raise ValueError(f"unknown hook action: {raw!r}")


def _as_field(raw: str) -> FieldName:
    if raw == "command":
        return "command"
    if raw == "file_path":
        return "file_path"
    if raw == "content":
        return "content"
    if raw == "old_text":
        return "old_text"
    raise ValueError(f"unknown hook field: {raw!r}")


def _build_condition(item: dict[str, str]) -> Condition:
    operator = item.get("operator", "regex_match")
    if operator != "regex_match":
        raise ValueError(f"unsupported hook operator: {operator!r}")
    return Condition(field=_as_field(item["field"]), pattern=re.compile(item["pattern"]))


def parse_rule(text: str) -> Rule:
    if not text.startswith("---\n"):
        raise ValueError("rule file is missing YAML frontmatter")
    end = text.find("\n---\n", 4)
    if end == -1:
        raise ValueError("rule file has unterminated YAML frontmatter")

    header = text[4:end]
    message = text[end + 5 :].strip()

    meta: dict[str, str] = {}
    raw_conditions: list[dict[str, str]] = []
    in_conditions = False

    for line in header.splitlines():
        if not line.strip():
            continue
        if in_conditions:
            stripped = line.lstrip()
            if stripped.startswith("- "):
                raw_conditions.append({})
                key, _, val = stripped[2:].partition(":")
                raw_conditions[-1][key.strip()] = _unquote(val)
                continue
            if line.startswith("  ") and raw_conditions:
                key, _, val = stripped.partition(":")
                raw_conditions[-1][key.strip()] = _unquote(val)
                continue
            in_conditions = False

        key, sep, val = line.partition(":")
        if not sep:
            raise ValueError(f"malformed frontmatter line: {line!r}")
        key = key.strip()
        if key == "conditions":
            in_conditions = True
            continue
        meta[key] = _unquote(val)

    event = _as_event(meta["event"])
    action = _as_action(meta.get("action", "warn"))
    enabled = meta.get("enabled", "true").lower() == "true"

    if raw_conditions:
        conditions = tuple(_build_condition(item) for item in raw_conditions)
    elif "pattern" in meta:
        conditions = (Condition(field="command", pattern=re.compile(meta["pattern"])),)
    else:
        raise ValueError(f"rule {meta.get('name')!r} has neither pattern nor conditions")

    return Rule(
        name=meta["name"],
        enabled=enabled,
        event=event,
        action=action,
        conditions=conditions,
        message=message,
    )


def load_rules(rules_dir: Path = RULES_DIR) -> list[Rule]:
    rules: list[Rule] = []
    for path in sorted(rules_dir.glob("*.md")):
        rule = parse_rule(path.read_text(encoding="utf-8"))
        if rule.enabled:
            rules.append(rule)
    return rules


def _as_str(value: object) -> str:
    return value if isinstance(value, str) else ""


def extract_targets(
    tool_name: str, args: dict[str, object]
) -> tuple[Event, list[dict[FieldName, str]]] | None:
    if tool_name == "run_command":
        return ("bash", [{"command": _as_str(args.get("CommandLine"))}])

    if tool_name == "write_file":
        return (
            "file",
            [
                {
                    "file_path": _as_str(args.get("Path")),
                    "content": _as_str(args.get("Content")),
                    "old_text": "",
                }
            ],
        )

    if tool_name == "edit_file":
        file_path = _as_str(args.get("Path"))
        edits = args.get("Edits")
        if isinstance(edits, list):
            targets: list[dict[FieldName, str]] = []
            for entry in edits:
                if isinstance(entry, dict):
                    targets.append(
                        {
                            "file_path": file_path,
                            "content": _as_str(entry.get("Replacement")),
                            "old_text": _as_str(entry.get("Target")),
                        }
                    )
            return ("file", targets)
        return (
            "file",
            [
                {
                    "file_path": file_path,
                    "content": _as_str(args.get("Replacement")),
                    "old_text": _as_str(args.get("Target")),
                }
            ],
        )

    return None


def _rule_matches(rule: Rule, target: dict[FieldName, str]) -> bool:
    return all(cond.pattern.search(target[cond.field]) is not None for cond in rule.conditions)


def evaluate(payload: dict[str, object], rules: list[Rule]) -> dict[str, str]:
    tool_call = payload.get("toolCall")
    if not isinstance(tool_call, dict):
        return {"decision": "allow"}

    tool_name = _as_str(tool_call.get("name"))
    raw_args = tool_call.get("args")
    args: dict[str, object] = raw_args if isinstance(raw_args, dict) else {}

    extracted = extract_targets(tool_name, args)
    if extracted is None:
        return {"decision": "allow"}

    event, targets = extracted
    blocked: list[Rule] = []
    warned: list[Rule] = []

    for rule in rules:
        if rule.event != event:
            continue
        if any(_rule_matches(rule, target) for target in targets):
            if rule.action == "block":
                blocked.append(rule)
            else:
                warned.append(rule)

    if blocked:
        reason = "\n\n".join(f"[{r.name}] {r.message}" for r in blocked)
        return {"decision": "deny", "reason": reason}
    if warned:
        reason = "\n\n".join(f"[{r.name}] {r.message}" for r in warned)
        return {"decision": "force_ask", "reason": reason}
    return {"decision": "allow"}


def main() -> None:
    payload: object = json.load(sys.stdin)
    if not isinstance(payload, dict):
        raise ValueError("hook input must be a JSON object")
    result = evaluate(payload, load_rules())
    json.dump(result, sys.stdout)


if __name__ == "__main__":
    main()
