---
name: warn-latex-in-eval-tests
enabled: true
event: file
conditions:
  - field: file_path
    operator: regex_match
    pattern: (tests/py/e2e/test_eval_e2e\.py|src/native/tests/unit/test_eval\.cpp)$
  - field: content
    operator: regex_match
    pattern: \\(frac|root|sqrt)\b
---

**LaTeX form in an eval test file.** Operation, precision, eval, literal, exact and closed-form tests must be written without LaTeX (`a/b`, `(a)⌄(b)`, `√(a)`), except `a^{b}` for `Pow` in e2e expressions. LaTeX forms (`\frac`, `\root`, `\sqrt`) belong only to LaTeX parse and render tests. See `docs/rules/ai/tests.md`.
