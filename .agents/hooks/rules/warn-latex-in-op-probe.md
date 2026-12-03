---
name: warn-latex-in-op-probe
enabled: true
event: bash
pattern: scripts/(probe\s+(eval|layers)|native_probe\s+(eval|tokens))\b[^|;&\n]*\\(frac|root|sqrt)\b
---

**LaTeX form in an op or eval probe.** Probe operation results, precision, literals, exact rules and promotions in flat op form (`a/b`, `(a)⌄(b)`, `√(a)`), never `\frac`, `\root` or `\sqrt`. LaTeX forms belong only to LaTeX parse and render pipeline checks (`editor`, `render`, `paint`). See `docs/rules/ai/tests.md`.
