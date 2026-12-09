# Probe tools

## 2026-11-23, chore/probe-tools cd23209: what native_probe does not show

`native_probe tokens` shunts the whole row. On an assignment the shunting_yard row is not the one evaluate walks: `tokens 'x=2+3'` gives `x  2  3  +  =`, while evaluate peels `x =` first (`value_tokens` in `eval.cpp`, an anonymous namespace) and shunts only `2 + 3`. Showing evaluate's row would need `value_tokens` in `eval.hpp`; a copy of the peel in the tool is not written. Left as it is.

`native_probe promote` shows apply's promotion steps (`promote_big`, `coerce`, `promote_complex`, `coerce`), not the real-first rewrite apply runs before them (`eval.cpp`, `TODO(#230)`): `promote root rat:-8/1 rat:1/3` shows `-8/1 1/3` unchanged through every step, while `apply root rat:-8/1 rat:1/3` is `Rational -512/1`, the degree `1/3` having become a power. Its help says so. Left as it is.

Since 2026-12-09 (fix/fractional-power-past-int64) an exact base's rational root whose power is past int64 also returns before those steps: `promote ^ rat:27/1 rat:41/3` shows `27/1 41/3` unchanged through every step, while `apply ^ rat:27/1 rat:41/3` is `BigReal 36472996377170786403`.

## 2026-11-23, chore/probe-tools af55a7b: the op alone in `probe layers` skips the exact rule

`scripts/probe layers "sin(π)" --unit RAD` gives `binding Rational 0/1` and `apply float 1.2246467991473532e-16` (`sin dbl:0x1.921fb54442d18p+1`); `native_probe apply` on that operand gives the same float, and `native_probe eval "sin(π)" --unit RAD` gives `Rational 0/1`. The op-alone row reads the operands as values (`root_operands`), so the exact rule, which reads the token, never runs there. A binding exact, apply double split on such a case is the exact rule, not a bug.

## 2026-12-03, feat/probe-ref-and-src: standalone mypy on scripts/probes/ fails on tcalc.ui.styles shadowing

Running `make typecheck` (`python -m mypy` with no arguments, using `pyproject.toml`'s `files = ["src", "scripts/stubgen", "scripts/probes"]`) passes with 0 errors across all 114 files. Running `mypy scripts/probes/app.py` (or `mypy scripts/probes/`) on its own fails with:

`scripts/probes/app.py:23: error: Module "tcalc.ui.styles" has no attribute "apply_theme"  [attr-defined]`

Cause: `src/tcalc/ui/` contains both `src/tcalc/ui/styles.py` and a directory `src/tcalc/ui/styles/` holding only `common.qss` (no `__init__.py`). When mypy resolves `tcalc.ui.styles` lazily from `mypy_path = "stubs:src"` without `src` in the explicit target list, it treats `src/tcalc/ui/styles/` as an empty namespace package shadowing `styles.py`. Passing `--no-namespace-packages` causes mypy to treat editable-installed `tcalc` as `import-untyped`.

No code or test references the path `ui/styles` directly (`src/tcalc/ui/styles.py:24` discovers QSS files via `_UI_DIR.rglob("*.qss")`), so moving `src/tcalc/ui/styles/common.qss` to a non-colliding folder such as `src/tcalc/ui/qss/common.qss` resolves the shadowing without code changes.


## 2026-12-04, feat/probe-ref-and-src: Decoupled probe architecture (`scripts/probes/reference.py` deleted)

Measured 28 representative cases across every historical math, eval, and precision finding directly through the already-open e2e `calc_native` API (`tokenize_string`, `shunting_yard`, `evaluate`, `apply`, `decimal_text`) plus existing `scripts/native_probe` and C++ unit tests: all 28 categories are already observable without adding new pybind11 bindings (zero missing C++ layers cleared the >= 10 historical cases threshold).

Rejected alternatives:

- **Python RPN walker and `op_table()` oracle (`scripts/probes/reference.py`, deleted):** Duplicated `eval.cpp` in Python (675 lines), drifted on sums, products, based logarithms, and subscript constants, and introduced its own crash and hang inputs in round-2 testing (8 SIGFPE/hang cases and 168 `OverflowError`s on real e2e inputs such as `0.5^{1e300}`, `1e16!`, and `1.3e+155657055180967490`).
- **Native wider Boost oracle (`cpp_bin_float_100`):** Reusing Boost breaks oracle independence (Boost upgrade regressions such as `#303` grade as `0 ulp`), provides no certified ball bounds, and would touch ~5,250 lines of production kernels.
- **Native `evaluate_traced` step-trace binding (`2026-12-03-probe-step-trace-design.md`, deleted):** Zero missing C++ layers met the >= 10 case threshold for expanding `calc_native`, and it still required maintaining a Python `OpId -> flint` table with TCalc contract copies.

Adopted decoupled architecture (`docs/superpowers/specs/2026-12-04-probe-decoupled-design.md`):

- TCalc probing (`eval`, `layers`, UI commands, `--src`, `--vs`, `--only`) uses only the already-open e2e `calc_native` and PySide6 APIs, with zero changes to `src/native/` and `scripts/probe` restored to its 4-line bash launcher.
- Standalone `probe ref` (`scripts/probes/flint_ref.py`, `ref_cmd.py`) evaluates raw Python/`python-flint` expressions directly in `with ctx.workdps(digits):` via a 14-line restricted `ast.parse(..., mode="eval")` node walker (zero Python `eval()`, zero literal rewriting).
- Pure numeric `probe grade` (`grade.py`, `grade_cmd.py`) grades value rows against `--expected EXPR` purely in `python-flint` and compares two tables across all layers.

Round-2 bugs fixed in the same change:

- Deleted `bigreal_residual` (which called Boost `calc_native.apply(Sub)` after truncating flint to 80 digits, masking Boost 1.90 `BigReal(1)/BigReal(3)` `-3.33e-81` residual as `0`) in favor of flint-only `_big_grade`.
- Replaced `Fraction(Decimal(text))` on `BigReal`/`BigComplex` with direct `arb(text)` inside `ctx.workdps(digits)`, eliminating the hang on huge exponents such as `1.3e+155657055180967490`.
- Capped `format_ref` on huge `fmpq` values past `digits + 2` chars to scientific notation; normalized `-0.0` to `0.0` in `double_of`; reported `off by <residual>` on zero references and strictly outside-ball near-zero errors (`sqrt(2)**2 - 2`); added `allow_abbrev=False`, pre-command `--src`, `layers.py` `structural_split(branch) is not None` (`ParenSplit` on `(\frac{1}{2},3)`), and skipped `__pycache__` in `test_probe_cli_src_flag`.
