# Decoupled Probe Architecture: Native E2E Pipeline + Standalone Flint Reference

Branch: `feat/probe-ref-and-src`. Replaces the untracked `2026-12-03-probe-step-trace-design.md` draft.

## Intent and Why

`scripts/probes/reference.py` grew into a 675-line second calculator in Python: it walked `shunting_yard` RPN (`_eval_tokens`), descended into parens, calls, and LaTeX tokens, copied TCalc's exact rules (`_exact_root`, `_exact_log10`, real-first roots, C99 cuts, truncating `mod`/`intdiv`, angle units), and mapped all 51 ops from `calc_native.op_table()` onto `python-flint`. That duplicated TCalc's own evaluator, created its own crash and hang bugs (SIGFPE, `OverflowError`, `1e16!` hang, `Fraction(Decimal)` hang), and demanded its own verification suite.

Meanwhile, measuring 28 representative cases across every historical math/eval/precision finding (`literal_value`, `promote`, `coerce`, domain/range promotion, `exact` rules, `#303` guard-limb, `rational-overflow`, chained precision) directly through the already-open `calc_native` e2e API (`tokenize_string`, `shunting_yard`, `evaluate`, `apply`, `decimal_text`) showed that all 28 categories are already observable through e2e `calc_native`. Narrow C++ internal checks (raw Boost, `promote` step-by-step, `kernel_of` under `apply`, single-token `literal_value("i3")`) already live in C++ unit tests (`src/native/tests/unit/`) and `scripts/native_probe`. Zero unexposed C++ layers meet the >= 10 historical cases threshold for adding new `calc_native` bindings.

The goal is a strict separation of concerns:

- TCalc probing (`eval`, `layers`, UI commands, `--src`, `--vs`) runs only TCalc's already-open `calc_native` and PySide6 pipeline, with zero duplicated evaluator logic and zero new C++ bindings.
- Mathematical reference lookup (`probe ref`) and numeric error/diff measurement (`probe grade`) are standalone, easy-to-use developer tools backed by `python-flint` directly, with zero TCalc syntax parsing, zero RPN walking, zero `op_table()` mapping, and zero AST rewriting.

## Goals, Non-Goals, and Anti-Goals

### Goals

- Delete `scripts/probes/reference.py` completely (no `_eval_tokens`, no `OP_MEANINGS`, no `op_table()` per-op dispatch, no TCalc contract copies in Python).
- Keep zero changes to `src/native/` (no new pybind11 bindings, no `evaluate_traced` hook in `eval.cpp`).
- Provide a clean standalone `scripts/probe ref` command that evaluates raw Python/`python-flint` expressions at `--digits N` and `--unit UNIT`, prints the certified `python-flint` value and certified nearest IEEE-754 double, and optionally measures ULP or flint residual against `--got VALUE`.
- Provide a clean `scripts/probe grade` command that compares two TCalc probe tables directly (value diffs, type changes, value/error flips, plus ULP/residual delta when expected values are present) or grades a table's value rows against an explicit `--expected EXPR`.
- Eliminate multi-command shell boilerplate in daily debugging with `--only LAYER` and one-shot `--vs DIR` on `eval` and `layers`.
- Fix the round-2 non-oracle probe quality bugs and boilerplate (`allow_abbrev=False`, `--src` pre-command and `--help` handling, unified no-input error, `layers.py` `structural_split` filter, `rows.py` `match value:`, `options.py` typed slimming, `test_probe_cli_src_flag` `__pycache__` isolation, and docs sync).

### Non-Goals

- Automatic `--ref` grading of arbitrary TCalc expressions inside `probe eval` or `probe layers`.
- Re-implementing TCalc's real-first root rule, exact `log10`, exact factorial chains, C99 branch-cut overrides, or LaTeX/RPN evaluation in Python.
- Moving `src/tcalc/ui/styles/common.qss` (already tracked separately as low-priority Issue `#307`).
- Changing `scripts/native_probe`.

### Anti-Goals

- No second evaluator or RPN walker in Python.
- No per-op `op_table()` dispatch table or `OpId -> flint` map in Python.
- No AST literal rewriting or magic string translation in `probe ref` (users write `fmpq(1, 3)` or `arb("0.1")` explicitly).
- No Boost-backed subtraction (`bigreal_residual` via `calc_native.apply(Sub)`) when computing residuals.
- No stringly-typed command dispatch (`module: str` / `importlib`) or `# type: ignore` shortcuts in `scripts/probes/`.

## Constraints

- Strictly typed Python 3.14 (`mypy` clean across the whole repo with zero `# type: ignore`, `ruff check` and `ruff format --check` clean).
- Closed domain sets stay `Enum` / `StrEnum` / frozen `dataclass` (`CommandName`, `OptionKey`, `Layer`, `Column`, `ValueType`, `OperandKind`, `GradeStatus`).
- `scripts/probe` stays its original 4-line bash launcher (`HEAD`, zero extra checks or worktree fallback logic; all validation lives in `scripts/probes/`).
- All repository files, docs, and comments in English; no em dashes, no horizontal rules in Markdown.

## Approaches Considered

1. **Approach C (Rejected: native `evaluate_traced` + single-op `OpId -> flint` grader, the `2026-12-03-probe-step-trace-design.md` draft):** Adds a thread-local trace hook to `src/native/lib/eval/eval.cpp` and binds it in `calc_native`, then grades each single step via a ~200-line `OpId -> flint` table with 4 TCalc contract copies. Rejected because zero missing native layers clear the >= 10 case threshold for new C++ bindings and it still maintains a per-op TCalc-to-flint mapping in Python.
2. **Approach A (Rejected: delete `flint` and `grade` completely, pure text diff only):** Removes all ULP and BigReal residual measurement from `scripts/probe`, forcing developers to write throwaway `python -c` scripts whenever checking precision or nearest doubles.
3. **Approach B + Option 2 (Selected: decoupled standalone `probe ref` on raw Python/`flint` + pure numeric `probe grade` + e2e `calc_native` probe):** Keeps zero new C++ bindings and zero duplicated TCalc evaluator/op-table code, while giving developers one-command `python-flint` reference values (`probe ref`), one-command ULP/residual grading (`--got` / `--expected`), and one-command two-build diffs (`probe grade old new` / `--vs DIR`).

## Detailed Design

### 1. Standalone `probe ref` (`scripts/probes/ref_cmd.py`)

`probe ref` does not import `calc_native` evaluation or parser APIs (only `calc_native.AngleUnit` for `--unit`). It passes `--digits N` (default `80`) directly to `with ctx.workdps(digits):` so `python-flint` computes natively at `N` digits (never computing at 80 and rounding down, and with no `shown_digits()` cap), and evaluates each input as a raw Python/`python-flint` expression via a ~14-line safe `ast.parse(..., mode="eval")` node walker (zero Python `eval()`, zero AST literal rewriting).

Namespace provided by `ref_cmd.py`:

- Types and exact constructors: `acb`, `arb`, `fmpq`, `fmpz`, `Fraction`, `Decimal`, `math`
- Constants (computed at working precision): `pi` (`arb.pi()`), `e` (`arb.const_e()`), `tau` (`2 * arb.pi()`), `phi` (`(1 + arb(5).sqrt()) / 2`), `i` (`acb(0, 1)`)
- Angle-unit-aware trig (respecting `--unit`: `RAD` direct, `DEG` half-turn 180, `GRAD` half-turn 200; using `acb.sin_pi`/`cos_pi`/`tan_pi`/`exp_pi_i` for `DEG`/`GRAD` so large arguments reduce accurately): `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `polar`
- Standard `acb` math helpers (lifting any `int`/`float`/`complex`/`fmpq`/`arb`/`acb` via `acb(x)`): `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`, `exp`, `ln`, `log10` (`acb(x).log() / arb.const_log10()`), `sqrt`, `cbrt` (`acb(x) ** fmpq(1, 3)`), `gamma`

Result normalization and formatting:

- Accepted return types: `fmpq`, `fmpz` (wrapped as `fmpq`), `int` (wrapped as `fmpq`), `arb` (wrapped as `acb`), `acb`, `float` (wrapped as `acb`), `complex` (wrapped as `acb`), `Fraction` (wrapped as `fmpq`). Any other return type or `eval` exception becomes a `Layer.PROBE` error row so batch inputs after it still run.
- `is_finite_ref`, `is_wide_zero`, `format_ref`, and `double_of` live in `ref_cmd.py` (or a small shared `flint_util.py` if shared with `grade.py` without duplicating code; left to builder).
- `format_ref(value, digits)`: prints short `fmpq` as `p/q`; when `len(str(value)) > digits + 2`, formats via `acb(value).real.str(digits, radius=False)` so huge integers like `fmpq(10**400)` or `fmpq(math.factorial(5000))` do not blow up table alignment.
- For a wide-zero ball (`is_wide_zero(ref)`): if `double_of(ref)` is certified (for example `sin(pi)` at `--digits 350` where both ends round to `0.0`), emits the `acb` ball text and `double = 0.0`; otherwise emits `GradeStatus.REFERENCE_TOO_WIDE`.
- Optional `--got VALUE`: allowed only with a single input expression (raises `ProbeError` if combined with multiple inputs). Measures `VALUE` against the computed reference using `grade.measure_value(got_text, ref)` and appends `got` and `error` columns to the row. Type resolution for `--got` (design call): explicit `OperandKind` prefixes (`dbl:`, `big:`, `cx:`, `bigcx:`, `rat:`, `int:`) select the exact `ValueType`; for a bare value without prefix, `i` selects `BigComplex`, `j` selects `complex`, `/` selects `Rational`, an integer selects `int`, hex `0x...` or a finite decimal with at most 17 significant digits selects `float`, and a longer or non-double-range decimal selects `BigReal`.

Example commands:

```
scripts/probe ref "fmpq(1, 3)" "exp(70)" "atanh(10**400 + i)" --digits 30
scripts/probe ref "sin(30)" --unit deg --digits 30
scripts/probe ref "ln(fmpq(4, 3)) / ln(3)" --digits 80 --got "0.26185950714291484"
```

### 2. Pure Numeric Grading and Two-Build Comparison (`scripts/probes/grade.py`, `scripts/probes/grade_cmd.py`)

`grade.py` contains no TCalc expression parser and no `OpId` table. It provides two clean capabilities:

1. **Numeric distance (`measure_value(type_label, value_text, reference) -> Grade`):**
   - `float` / `complex`: certified `ulps(got, want)` via IEEE-754 bit ordering. When `want == 0.0` and `got != 0.0`, formats as `off by <residual>` instead of a 19-digit ulp count. When `double_of(ref)` is `None` (wide ball) and `got` lies strictly outside the ball (`not ref_ball.contains(acb(got))`), reports `off by <residual>` instead of hiding the error behind `no single double`.
   - `int` / `Rational`: `exact` when `got == ref` (for `fmpq`) or `ref.contains(acb(got))` (for `acb`), else `off by <diff>`.
   - `BigReal` / `BigComplex`: unified flint-only `_big_grade` (deletes `bigreal_residual` and its Boost `calc_native.apply(Sub)` bug). Parses `BigReal`/`BigComplex` decimal text via `arb(text)` directly when exponent magnitude exceeds exact-fraction budget (eliminates the `Fraction(Decimal("1.3e+155657055180967490"))` hang). Reports `residual <r> rel <rel>`, avoiding bogus `0e+1120` formatting on zero-midpoint wide balls, and never hiding an outside-ball error behind `reference too wide`.
   - When `--got VALUE` is passed to `probe ref` without a TCalc type label, uses the explicit-prefix or syntax resolution rule in Section 1 (`dbl:`/`big:`/`cx:`/`bigcx:`/`rat:`/`int:`, or bare syntax).
2. **Table comparison (`compare(old_rows, new_rows, expected=None) -> str`):**
   - Indexes **all layers** present in `old` and `new` by `(input, layer)` (design call, so `--vs` works cleanly with `--only display`, `--only written`, `--only rpn`, and catches formatting or tokenization diffs alongside value diffs), rejecting duplicate `(input, layer)` keys within one run.
   - Keeps error rows (`CalculatorError`, `Error`, `RuntimeError`) alongside value rows so value-to-error and error-to-value flips are reported instead of silently dropped into `unpaired`.
   - For each shared key:
     - If both rows have identical `(type, value)`: counts as `same`.
     - If either row changed value, type, or flipped between value and error: counts as `changed` and emits a detail line `changed  <input>  <layer>  <old_type> <old_val> -> <new_type> <new_val>`.
     - When an explicit `--expected EXPR` is passed to `probe grade OLD NEW --expected EXPR` (design call: no lossy re-parsing of formatted `expected` or `error` table cells), grades `VALUE_LAYERS` rows against that fresh flint `Ref` at `--digits`, reports `better`/`worse` counts with ulp histograms, and emits `better` / `worse` detail lines with error deltas.
   - Prints summary counts (`same N changed M unpaired K`, plus ulp histograms and `better B worse W` when `--expected` is given), every changed/better/worse row, and every unpaired row.
3. **`probe grade` CLI (`grade_cmd.py`):**
   - `scripts/probe grade FILE --expected EXPR [--unit UNIT] [--digits N]`: grades every `VALUE_LAYERS` row in `FILE` against the flint reference `EXPR`, printing the table with `expected` and `error` columns.
   - `scripts/probe grade OLD_FILE NEW_FILE [--expected EXPR] [--unit UNIT] [--digits N]`: compares two tables via `compare()`.

### 3. E2E TCalc Commands, `--only LAYER`, and `--vs DIR`

- `eval_cmd.py` and `layers.py`: remove `--ref` and `grade.finish` calls. Attach `one.beside` (`test.*` columns) directly on value rows.
- `--only LAYER` (`OptionKey.ONLY`, validated against `Layer` enum): available on `eval` and `layers`. Filters the emitted rows to that layer so users never need `| grep -E '^input|  eval  '`.
- `--vs DIR` (`OptionKey.VS`, `Path`): available on `eval` and `layers`.
  - Validates `DIR` up front via `src_select.validate_src(DIR)`.
  - Reads and expands all inputs once in the parent (handling `-` stdin, `@NAME` defs, and `--test`/`-k`/`--field` once).
  - Runs the current build in-process to collect `new_rows`, and spawns an isolated child process (`sys.executable -m probes <cmd> --src <DIR> --unit <unit> [--only <layer>] -- <expanded_inputs...>`) to collect `old_rows` via `parse_rows(proc.stdout)`.
  - Prints `grade.compare(old_rows, new_rows)` directly.
  - Rejects `--vs` combined with `--src`? No, allowing `--src A --vs B` compares build `A` against build `B` cleanly (parent runs `A`, child runs `B`).
- `layers.py` cleanup:
  - Replace `any(t.kind == TokenKind.Latex for t in tokens)` with `split = calc_native.structural_split(branch); if split is not None:` so `ParenSplit` rows such as `(\frac{1}{2},3)` are shown and unreachable `NO_SPLIT` is deleted.
  - Remove redundant `clear_vars()` inside `_evaluate` (keep one clear per input before evaluation) and unproven `try` blocks around `tokenize_string`/`shunting_yard`.

### 4. Non-Oracle Probe Package Cleanup and CLI Ergonomics

- `cli.py`:
  - Keep `CommandName(StrEnum)` and exhaustive `match name:` lazy dispatch (`assert_never`). Remove unused `COMMANDS_BY_NAME`.
  - Pass `allow_abbrev=False` to both the main parser and every subparser so unsupported flags such as `probe ref 1/3 --ref 5` are rejected.
  - Remove duplicate command listing in `scripts/probe --help` (put `e.g. ...` inside subparser help, keep only aliases and call-form ops in epilog).
  - Exclude `OpId.Pow` (`pow=^`) from the `--help` ASCII aliases line so users are not misled into writing `2 pow 3`.
  - Give `grade` its own positional help text (`"one table to grade (with --expected) or two tables to compare; - reads stdin"`).
- `__main__.py` and `src_select.py`:
  - Skip `apply_src` when `-h` or `--help` appears before `--` so `scripts/probe eval --help --src /bad` still prints help.
  - Accept `--src DIR` cleanly either before `COMMAND` (`scripts/probe --src DIR eval 1/3`) or after `COMMAND` (`scripts/probe eval 1/3 --src DIR`): strip `--src` from the argv forwarded to `cli.run_cli` after `apply_src` validates it, while keeping `--src` documented in `--help`!
  - Keep `validate_src` (compatible extension suffix + `tcalc/__init__.py` + non-empty check) and `sys.path` filtering; drop `_loaded_src` check only if unnecessary? Keep `_loaded_src` only if tests need in-process safety, or let builder verify cleanly.
- `options.py`:
  - Replace `FlagKind` (7 variants, 3 single-use) + `_default` + 42-line `_add_flag` with a compact typed `Flag` spec (no `# type: ignore`), keeping `OptionKey(StrEnum)` and immutable `Options`.
  - Remove `APP_ANGLE_UNIT` rename alias (use `START_ANGLE_UNIT` directly).
  - Remove `--ref` option; rename `--ref-digits` to `--digits` (used by `ref` and `grade`); add `--got` (used by `ref`), `--expected` (used by `grade`), `--only` and `--vs` (used by `eval` and `layers`).
  - Centralize the empty-input check inside `read_inputs` (raises `ProbeError("no input: give INPUT..., - for stdin, or --test NODEID --field PATH")`), deleting the 4 inconsistent per-command checks in `editor.py`, `render.py`, `paint.py`, and `shot.py`, and deduplicating the repeated `-` stdin check in `grade_cmd.py`.
- `rows.py`:
  - Replace the 74-line `Arm` Protocol + `_Arm[T]` + `_ARMS` dict + `assert isinstance` with strictly typed `match value:` helpers for `exact_text`, `value_text`, and `_operand_kind` (zero `assert isinstance`).
  - Remove unused `ValueType.COLLECTION` and `_float_hex`.
- Cleanup of untracked superseded drafts:
  - Delete `docs/superpowers/specs/2026-12-03-probe-step-trace-design.md` and `docs/superpowers/plans/2026-12-03-probe-step-trace.md`.

### 5. Tests and Documentation

- `tests/py/e2e/test_probes_e2e.py`:
  - Remove tests of the deleted `reference.py` RPN walker and `OP_MEANINGS` table (`EXACT_CASES`, `BALL_CASES`, `test_oracle_op_coverage`, `test_oracle_agrees_with_native`, `test_oracle_neg_zero_imag_matches_native`, `bigreal_residual`).
  - Keep and add focused e2e tests for: `rows.py` formatting/round-trip, `probe ref` (exact `fmpq`, huge `fmpq` scientific cap, `acb` at `--digits`, `--unit deg/grad`, `sin(pi)` at 350 digits, `no single double`, `not finite`, `reference too wide`, `--got` ULP & BigReal/BigComplex residual, invalid expression `Layer.PROBE` error), `probe grade` (two-build diff with value changes, type changes, value/error flips, `--expected` ULP & BigReal residual including Boost 1.83 vs 1.90 case and `√(2)²-2` off-by zero), `probe layers` (`(\frac{1}{2},3)` split, `--only`, `--vs`), `probe eval` (`--only`, `--vs`), `allow_abbrev=False`, pre-command `--src`, `--help` with bad `--src`, empty-input error, `options`/`defs`/`testcase`/`editor` step parsing.
  - Fix `test_probe_cli_src_flag`: skip `__pycache__` when symlinking `src/tcalc` into `alt_src` so the real repo's `src/tcalc/__pycache__/` is never polluted.
- `docs/probe.md` and `docs/superpowers/findings/probe-tools.md`:
  - Update `docs/probe.md` for the decoupled `probe ref`, `probe grade`, `--only`, `--vs`, `--src` placement, `paint` `@NAME` ungrouped behavior, full 5-row example outputs, and the ~350-digit threshold for `sin(pi)`.
  - Update `docs/superpowers/findings/probe-tools.md` to record why the Python RPN/op-table oracle and `evaluate_traced` were rejected (0 missing C++ layers met the >= 10 case threshold; e2e `calc_native` covered 28/28 historical categories) and replace the stale `@_contract` entry.

## Left to the Builder

- Whether `flint` value helpers (`is_finite_ref`, `is_wide_zero`, `format_ref`, `double_of`, `eval_flint_expr`) live inside `ref_cmd.py` (imported by `grade.py`) or in a tiny ~70-line `flint_ref.py` helper module.
- Exact wording of `compare()` detail lines and `ProbeError` messages (consistent with existing `probe:` style).
- Exact structure of `Flag` in `options.py` so `add_arguments` passes `mypy` with zero `# type: ignore`.
- Whether `editor.py` keeps its current typed step ADT or simplifies further while preserving strict typing.
