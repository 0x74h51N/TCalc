---
name: warn-probe-loop
enabled: true
event: bash
pattern: \b(for|while)\b[\s\S]*\bdo\b[\s\S]*scripts/(native_)?probe\b|scripts/(native_)?probe\b[\s\S]*\$\{=|\$\{=[\s\S]*scripts/(native_)?probe\b
---

**A probe inside a shell loop.** Run `scripts/probe` and `scripts/native_probe` as plain calls: several cases go in one call (`scripts/probe eval 'A' 'B'`, or one per line on stdin with `-`), and two builds compare in one call with `--vs`. A `for` or `while` loop or a `${=...}` word split around a probe is hand-made scripting the probe already does, and in zsh it breaks on word splitting. See `docs/probe.md`.
