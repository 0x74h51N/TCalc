# Decoupled Probe Architecture Implementation Plan

**Goal:** Delete the duplicated Python RPN evaluator and `op_table()` oracle (`scripts/probes/reference.py`), replace it with a standalone raw-Python/`python-flint` `probe ref` and pure numeric/diff `probe grade`, add `--only` and one-shot `--vs DIR` to `eval` and `layers`, fix all round-2 non-oracle probe bugs and boilerplate, and write clear runnable usage documentation.

**Architecture:** Strict separation of concerns with zero changes to `src/native/`. TCalc probing (`eval`, `layers`, UI commands, `--src`, `--vs`) uses only the already-open e2e `calc_native` and PySide6 APIs. Mathematical reference evaluation (`flint_ref.py` + `ref_cmd.py`) evaluates raw Python/`python-flint` expressions directly in `with ctx.workdps(digits):` with zero AST rewriting and zero TCalc syntax parsing. Numeric error measurement and all-layer table diffing (`grade.py` + `grade_cmd.py`) run purely in `python-flint` with zero Boost subtraction.

**Tech Stack:** Python 3.14 (strict `mypy`, `ruff`), `python-flint` (`arb`, `acb`, `fmpq`, `fmpz`, `ctx`), `calc_native` (read-only existing e2e API), PySide6 (existing UI commands), pytest.

**Spec:** [docs/superpowers/specs/2026-12-04-probe-decoupled-design.md](../specs/2026-12-04-probe-decoupled-design.md)

## Review Focus

The five highest-risk invariants to verify during implementation and review:

1. **Oracle independence in `grade.py`:** Zero calls to `calc_native.apply` or Boost when measuring residuals (`_big_grade` runs purely in `python-flint`, catching Boost 1.90 `BigReal(1)/BigReal(3)` `-3.33e-81` residual accurately).
2. **Bounded flint parsing and formatting in `flint_ref.py`:** Huge exponents (`1.3e+155657055180967490` and beyond `decimal.MAX_EMAX`) parse directly via `arb(text)` without hanging (while invalid syntax raises `ValueError` -> `ProbeError`, never `not finite`), huge `fmpq` values (`fmpq(10**400)`) format in scientific notation past `digits + 2` chars inside `ctx.workdps(digits)`, and `double_of` keeps exact `fmpq` conversion and normalizes `-0.0` to `0.0`.
3. **Zero-ref and near-zero ball grading in `grade.py`:** Nonzero error against `0.0` or strictly outside a wide near-zero ball (`sqrt(2)^2 - 2`) prints `off by <residual>` rather than a 19-digit ulp count or `no single double` / `reference too wide`.
4. **All-layer `compare()` and one-shot `--vs DIR`:** Comparing two builds diffs every layer present (including value changes, type changes, value/error flips, and unpaired rows), reads stdin/defs/`--test` once in the parent, and never leaks `src/tcalc/__pycache__` in tests.
5. **CLI ergonomics and strict typing:** `allow_abbrev=False` on every parser, `--src` accepted before or after `COMMAND` and skipped on `-h`/`--help`, zero `# type: ignore` and zero `assert isinstance` across `scripts/probes/`, zero changes in `src/native/`.

## File Structure

- **Create:** `scripts/probes/flint_ref.py`: Shared `python-flint` expression evaluator, precision context, `format_ref`, `double_of`, and bounded `BigReal`/`BigComplex` decimal parsers (~120 lines).
- **Delete:** `scripts/probes/reference.py`: Remove the 675-line Python RPN walker, `OP_MEANINGS`, and `op_table()` mapping.
- **Modify:** `scripts/probes/rows.py`: Replace `Arm`/`_Arm[T]`/`assert isinstance` with typed `match value:`, add `Column.GOT`, remove unused `ValueType.COLLECTION` and `_float_hex`.
- **Modify:** `scripts/probes/grade.py`: Pure numeric `measure_value`, `infer_got_type`, `grade_rows`, unified flint-only `_big_grade`, all-layer `compare(old, new, expected=None)`, and shared `filter_layer` + `run_vs` helper.
- **Modify:** `scripts/probes/ref_cmd.py`: Standalone `probe ref` on raw Python/`python-flint` expressions with `--digits`, `--unit`, and single-input `--got VALUE`, plus module usage docstring.
- **Modify:** `scripts/probes/grade_cmd.py`: 1-table `--expected EXPR` grading or 2-table `compare(old, new, expected=...)`, using shared single-stdin check, plus module usage docstring.
- **Modify:** `scripts/probe`: Restore to the original 4-line bash launcher from `HEAD` (remove the worktree `.venv` fallback and `-x` bash checks; all checks live in `scripts/probes/`).
- **Modify:** `scripts/probes/src_select.py` and `scripts/probes/__main__.py`: Add `has_help_flag` and `strip_src` so `--src` works before or after `COMMAND` and skips validation on `-h`/`--help`.
- **Modify:** `scripts/probes/options.py`: Replace `FlagKind` + `_default` + `_add_flag` with compact strictly typed `Flag` (zero `# type: ignore`), drop `APP_ANGLE_UNIT` and `--ref`, rename `--ref-digits` to `--digits`, add `--got`, `--expected`, `--only`, `--vs`, centralize empty-input error in `read_inputs`, export `check_single_stdin`, allow custom positional help/metavar.
- **Modify:** `scripts/probes/cli.py`: Keep `CommandName(StrEnum)` + typed `match` lazy dispatch, add `allow_abbrev=False` to main parser and every subparser, remove `COMMANDS_BY_NAME` and duplicate `--help` command list, exclude `OpId.Pow` (`pow=^`) from ASCII aliases, give `grade` dedicated positional help.
- **Modify:** `scripts/probes/eval_cmd.py` and `scripts/probes/layers.py`: Remove `--ref`/`finish`, add `--only` and `--vs`, fix `layers.py` `structural_split(branch) is not None` filter, remove redundant `clear_vars` and unproven `try` blocks, add concise usage docstrings.
- **Modify:** `scripts/probes/editor.py`, `scripts/probes/render.py`, `scripts/probes/paint.py`, `scripts/probes/shot.py`: Remove redundant per-command empty-input checks now enforced by `read_inputs`.
- **Modify:** `docs/probe.md`, `docs/dev.md` (line 53 stale `--ref` example), and `docs/superpowers/findings/probe-tools.md`: Complete, verified usage guide (including `probe ref` syntax, `probe grade`, `--only`, `--vs`, `--src`, `paint` `@NAME`, 5-row examples, ~350-digit `sin(pi)` threshold, updated module map) and updated findings log.
- **Modify:** `tests/py/e2e/test_probes_e2e.py` and `tests/py/unit/test_agent_hooks.py` (lines 138, 145 stale `--ref` mock strings): Delete `reference.py` RPN/op-table tests, fix `test_probe_cli_src_flag` `__pycache__` symlink bug, add focused tests covering all new behavior and all 5 Review Focus items.

## Task 1: Create `flint_ref.py`, slim `rows.py`, and delete `reference.py`

**Files:**
- Create: `scripts/probes/flint_ref.py`
- Modify: `scripts/probes/rows.py`
- Delete: `scripts/probes/reference.py`

- [ ] **Step 1: Write `scripts/probes/flint_ref.py`**

Create `scripts/probes/flint_ref.py` containing:
- Module docstring summarizing raw Python/`python-flint` expression evaluation (`fmpq(1, 3)`, `arb("0.1")`, `pi`, `e`, `tau`, `phi`, `i`, trig helpers respecting `AngleUnit`, and `acb` math helpers).
- Constants and types: `DEFAULT_DIGITS = 80`, `type Ref = fmpq | acb`, and `GradeStatus(StrEnum)` (`EXACT`, `NOT_FINITE`, `NO_SINGLE_DOUBLE`, `REFERENCE_TOO_WIDE = "reference too wide, raise --digits"`, `NOT_GRADED`).
- `ball_of(value: Ref | arb) -> acb`, `is_finite_ref(value: Ref) -> bool`, `is_wide_zero(value: Ref) -> bool`, and `_as_acb(value: object) -> acb` (handles `acb`, `arb`, `fmpq`, `fmpz`, `int`, `float`, `complex`, `Fraction` via `fmpq(v.numerator, v.denominator)`, and `Decimal` via `arb(str(v))`; rejects `bool`).
- `double_of(value: Ref, digits: int = DEFAULT_DIGITS) -> float | complex | None`:
  - Exact `fmpq` branch first: `float(Fraction(int(value.p), int(value.q)))` (catching `OverflowError` -> `math.copysign(math.inf, int(value.p))`), so exact fractions like `fmpq(1, 3)` still yield `0.3333333333333333` even at `--digits 10`.
  - For `acb`: enters `with ctx.workdps(max(ctx.dps, digits)):` so `part.lower()` / `part.upper()` never degrade to default 15-digit precision when called outside a `workdps` block, normalizes `-0.0` to `0.0`, and returns `float` if `imag == 0` else `complex`, or `None` when endpoints differ.
- `format_ref(value: Ref, digits: int) -> str`: for `fmpq`, returns `str(value)` when `len(str(value)) <= digits + 2`, otherwise enters `with ctx.workdps(digits):` and returns `acb(value).real.str(digits, radius=False)`; for `acb`, returns `value.real.str(digits, radius=False)` when `value.imag.is_zero()`, else `value.str(digits, radius=False)`.
- `fraction_of(text: str) -> fmpq`: parses integer or `p/q` rational text cleanly via `Fraction` -> `fmpq(f.numerator, f.denominator)` (raises `ValueError`/`ZeroDivisionError` on invalid input).
- `finite_decimal_of(text: str) -> arb | None`: parses TCalc `BigReal` decimal text directly via `arb(text)` inside the active `ctx.workdps` (no `Fraction`/`Decimal`, so huge exponents like `1.3e+155657055180967490` and exponents above `decimal.MAX_EMAX` parse in sub-millisecond time). Returns `None` ONLY for explicit non-finite strings (`inf`/`+inf`/`-inf`/`nan`/`infinity`); raises `ValueError` on invalid syntax so callers report `ProbeError` instead of silently grading malformed text as `not finite`.
- `finite_big_complex_of(text: str) -> acb | None`: parses TCalc `BigComplex` text (`a+bi`, `a-bi`, `bi`, `i`, `-i`, `a+i`, `a-i`, supporting `i` and Unicode `𝑖`) by splitting real and imaginary parts cleanly (avoiding splitting on exponent signs `e+`/`e-`) and calling `finite_decimal_of` on each part (returns `None` only on non-finite parts, raises `ValueError` on invalid syntax).
- `_trig_namespace(unit: calc_native.AngleUnit)` and `_eval_namespace(unit: calc_native.AngleUnit) -> dict[str, object]`:
  - Types/modules: `acb`, `arb`, `fmpq`, `fmpz`, `Fraction`, `Decimal`, `math`.
  - Constants evaluated at current `ctx.dps`: `pi = arb.pi()`, `e = arb.const_e()`, `tau = 2 * arb.pi()`, `phi = (1 + arb(5).sqrt()) / 2`, `i = acb(0, 1)`.
  - Angle-unit-aware trig (`sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `polar`):
    - `RAD`: calls `_as_acb(x)` methods directly, with `polar(x) = (acb(0, 1) * _as_acb(x)).exp()` (works on `acb` and `complex`).
    - `DEG` (half-turn `180`) and `GRAD` (half-turn `200`): never performs Python 53-bit `z / half`; for exact `int | fmpz | fmpq | Fraction`, reduces `q = fmpq(z) / half` modulo 2 (`q = q - 2 * (q / 2).floor()`) before calling `acb(q).sin_pi()` / `cos_pi()` / `tan_pi()` / `exp_pi_i()` so huge arguments like `sin(10**40 + 30)` reduce with full precision; for non-exact inputs, computes `(_as_acb(z) / half).sin_pi()` / `cos_pi()` / `tan_pi()` / `exp_pi_i()`, and scales `asin`/`acos`/`atan` by `half / arb.pi()`.
  - Standard `acb` helpers (all lifting arguments via `_as_acb(x)`): `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`, `exp`, `ln`, `log10`, `sqrt`, `cbrt`, `gamma`.
- `eval_flint(expr: str, unit: calc_native.AngleUnit, digits: int) -> Ref`:
  - Runs inside `with ctx.workdps(digits):` directly (never forcing an 80-digit floor).
  - Evaluates raw Python/`python-flint` syntax via a ~14-line safe `ast.parse(expr, mode="eval")` node walker (zero Python `eval()`, zero AST literal rewriting).
  - Rejects `bool`; normalizes `int | fmpz | fmpq | Fraction` to `fmpq`, `Decimal` to `acb(arb(str(v)))`, and `arb | acb | float | complex` to `acb`.
  - Raises `ProbeError(f"cannot evaluate {expr!r}: {error}")` on syntax/runtime error or unsupported return type.

- [ ] **Step 2: Slim `scripts/probes/rows.py`**

Edit `scripts/probes/rows.py`:
- Add `GOT = "got"` to `Column(StrEnum)`.
- Remove unused `COLLECTION = "Collection"` from `ValueType(StrEnum)`.
- Delete `Arm` Protocol, `_Arm[T]`, `_ARMS`, `arm()`, and `_float_hex` (lines 135-218).
- Replace with three strictly typed `match value:` helpers (checking `case bool(): raise TypeError("unsupported CalcValue type: bool")` before `case int():` so `bool` is never accepted as `int`):
  - `_operand_kind(value: CalcValue) -> OperandKind`
  - `exact_text(value: CalcValue) -> str`
  - `value_text(value: CalcValue) -> str`
- Update `operand_input` to call `_operand_kind(value)` and `exact_text(value)`.
- Remove unused `Callable` and `Protocol` imports.

- [ ] **Step 3: Delete `scripts/probes/reference.py`**

Remove `scripts/probes/reference.py` completely using `rm scripts/probes/reference.py`.

- [ ] **Step 4: Quick smoke verification for Task 1**

Run a quick check in the sandbox to verify `flint_ref.py` and `rows.py` import cleanly, handle `1.3e+155657055180967490` without hanging, normalize `sin(pi)` at 350 digits to `0.0`, and cap `fmpq(10**400)` formatting:
```bash
PYTHONPATH=src:scripts .venv/bin/python -c '
import calc_native
from flint import ctx, fmpq
from probes.flint_ref import eval_flint, format_ref, double_of, finite_decimal_of
RAD = calc_native.AngleUnit.RAD
assert format_ref(eval_flint("fmpq(1, 3)", RAD, 80), 80) == "1/3"
assert len(format_ref(fmpq(10**400), 30)) < 50
with ctx.workdps(350):
    d = double_of(eval_flint("sin(pi)", RAD, 350))
    assert d == 0.0 and str(d) == "0.0"
with ctx.workdps(80):
    assert finite_decimal_of("1.3e+155657055180967490") is not None
print("Task 1 smoke OK")
'
```

## Task 2: Rewrite `grade.py`, `ref_cmd.py`, and `grade_cmd.py`

**Files:**
- Modify: `scripts/probes/grade.py`
- Modify: `scripts/probes/ref_cmd.py`
- Modify: `scripts/probes/grade_cmd.py`

- [ ] **Step 1: Rewrite `scripts/probes/grade.py`**

Rewrite `scripts/probes/grade.py` with zero imports from `reference.py` and zero calls to `calc_native.apply`:
- Module docstring explaining pure numeric grading (`measure_value`, `grade_rows`) and all-layer table comparison (`compare`, `run_vs`).
- Keep `RESIDUAL_DIGITS = 3`, `MAGNITUDE_BITS`, `HISTOGRAM_TOP = 9`, `VALUE_LAYERS`, `_place`, `ulps`, `Grade`, `_UNGRADED`.
- Pure numeric helpers (all taking `digits: int` explicitly, running inside `with ctx.workdps(digits):` at the public entrypoints):
  - `_expected_text(reference: Ref, digits: int) -> str`
  - `_double_grade(got: complex, reference: Ref, digits: int) -> Grade`:
    - When `double_of(reference)` is `None` and `got` is finite and strictly outside `ball_of(reference)`, returns `off by <residual>` (fixes `sqrt(2)^2 - 2` near-zero ball hiding error).
    - When `want == 0` and `got != 0`, returns `off by <residual>` instead of a 19-digit ulp count.
    - Otherwise returns `N ulp` (or `N ulp, M ulp` for complex) with `max(measured)`.
  - `_exact_grade(got: fmpq, reference: Ref, digits: int) -> Grade`
  - `_residual_text(residual: acb) -> str`: prevents bogus `0e+1120` on zero-midpoint wide balls.
  - `_big_grade(text: str, reference: Ref, digits: int, *, is_complex: bool) -> Grade`: unified flint-only grader for `BigReal` and `BigComplex`, using `finite_decimal_of` / `finite_big_complex_of`; formats `expected` with `exact.str(RESIDUAL_DIGITS)` when `is_wide_zero(exact)` (avoiding bogus `0e+1` / `0e-80 + 0e+1j`), and formats zero-midpoint `rel` parts safely via `_residual_text`.
- `infer_got_type(raw: str) -> tuple[ValueType, str]`:
  - Checks explicit `OperandKind` prefixes (`dbl:`, `big:`, `cx:`, `bigcx:`, `rat:`, `int:`) first; strips prefix and maps to the corresponding `ValueType` (for `dbl:` hex or decimal; for `cx:` `re,im` hex/decimal or Python complex string). Rejects `list:` and any unknown `prefix:` with `ProbeError`.
  - For bare values (no prefix): `stripped = raw.strip()`; ends with `i` or `𝑖` (and is not `inf`/`infinity`) -> `BIG_COMPLEX`; contains `j`/`J` -> `COMPLEX`; contains `/` -> `RATIONAL`; pure integer `[+-]?[0-9]+` -> `INT`; signed or unsigned hex (`stripped.lstrip("+-").lower().startswith("0x")`) -> `FLOAT`; decimal/scientific number: count significant digits (after stripping sign, exponent, decimal point, and leading zeros); if significant digit count <= 17, `math.isfinite(float(stripped))`, AND (`float(stripped) != 0.0` or mantissa is zero, so double underflow like `"1e-400"` is NOT misclassified as `0.0` `FLOAT`) -> `FLOAT`, else `BIG_REAL`.
- `measure_value(type_label: str, value_text: str, reference: Ref, digits: int) -> Grade`:
  - Returns `_UNGRADED` (`GradeStatus.NOT_GRADED`) for error or non-scalar `type_label`s (`"Error"`, `"CalculatorError"`, `"RuntimeError"`, `"Collection"`, `"str"`).
  - Dispatches on `ValueType` (`FLOAT`, `COMPLEX`, `INT`, `RATIONAL`, `BIG_REAL`, `BIG_COMPLEX`), parsing `INT` via `int(...)` (rejecting `"int:1/2"`), `RATIONAL` via `fraction_of` (catching `ZeroDivisionError`), `FLOAT` via `float.fromhex` / `float`, `COMPLEX` stripping spaces and handling `re,im` hex/decimal or `complex(...)`, and `BIG_REAL`/`BIG_COMPLEX` via `finite_decimal_of`/`finite_big_complex_of`. Any parse failure raises `ProbeError`. Checks `is_finite_ref(reference)` and returns `Grade`.
- `grade_rows(rows: Sequence[Row], expected_expr: str, unit: calc_native.AngleUnit, digits: int) -> list[Row]`:
  - Evaluates `reference = eval_flint(expected_expr, unit, digits)` once inside `with ctx.workdps(digits):`, then attaches `Column.EXPECTED` and `Column.ERROR` to every `row` whose `row.layer in VALUE_LAYERS` (returning non-value rows untouched).
- All-layer `compare(old: Sequence[Row], new: Sequence[Row], *, expected_expr: str | None = None, unit: calc_native.AngleUnit = START_ANGLE_UNIT, digits: int = DEFAULT_DIGITS) -> str`:
  - Indexes **all rows** (keeping error rows alongside value rows): enforces unique `(row.input, row.layer)` on `VALUE_LAYERS` (raising `ProbeError` on duplicate value-layer keys), and disambiguates repeated non-value keys (such as `Layer.ROUND_TRIP` when two inputs evaluate to the same `written` text, `Layer.PAINT`, or repeated `Layer.EDITOR` steps) by per-key occurrence index `(row.input, row.layer, occurrence)`.
  - For every shared key in sorted order:
    - If `(old_row.type, old_row.value) == (new_row.type, new_row.value)`: counts as `same`.
    - When `expected_expr is not None` and `layer in VALUE_LAYERS`: grades both `old_row` and `new_row` against the fresh flint `Ref` at `digits`, tracks ulp histograms across all `VALUE_LAYERS` rows in `old` and `new`, and if `ulps` (then `abs_error`) improved/regressed, counts `better`/`worse` and emits `better` / `worse` detail line with error deltas (replacing `changed` for that row so each differing row emits one clean line); otherwise if `(type, value)` differs, counts `changed` and emits `changed  <input>  <layer>  <old_type> <old_val> -> <new_type> <new_val>`.
    - When `expected_expr is None` (or non-value layer): if `(type, value)` differs, counts `changed` and emits `changed  <input>  <layer>  <old_type> <old_val> -> <new_type> <new_val>`.
  - Emits summary lines:
    - Always: `same N changed M unpaired K`.
    - When `expected_expr is not None`: also emits `old  ulp ...`, `new  ulp ...`, and `better B worse W`.
    - Followed by every `changed` / `better` / `worse` detail line, then every `unpaired  <input>  <layer>` line.
- Shared helpers for `eval_cmd.py` and `layers.py`:
  - `validate_vs(vs_dir: Path) -> Path`: calls `src_select.validate_src(vs_dir)`, catching `SrcError` and raising `ProbeError(str(error).replace("--src", "--vs"))` so CLI prints `probe: ...` with `EXIT_USAGE` up front before Qt or evaluation starts.
  - `filter_layer(rows: Sequence[Row], only: Layer | None) -> list[Row]`: filters `rows` to `only` when `only is not None` (preserving `Layer.PROBE` error rows so input errors are never silently swallowed).
  - `run_vs(command: str, input_texts: Sequence[str], unit: calc_native.AngleUnit, only: Layer | None, vs_dir: Path, new_rows: Sequence[Row]) -> str`: spawns `[sys.executable, "-m", "probes", command, "--src", str(vs_dir), "--unit", unit.name, *(("--only", str(only)) if only is not None else ()), "--", *input_texts]` with `stdin=subprocess.DEVNULL` and `PYTHONPATH` pointing at `scripts` (so `-m probes` works from any cwd), raises `ProbeError` on non-zero child exit, parses `old_rows = parse_rows(proc.stdout)`, and returns `compare(old_rows, new_rows)`.

- [ ] **Step 2: Rewrite `scripts/probes/ref_cmd.py`**

Rewrite `scripts/probes/ref_cmd.py`:
- Add a clear usage docstring showing examples (`probe ref "fmpq(1, 3)" "exp(70)" --digits 30`, `probe ref "sin(30)" --unit deg`, `probe ref "ln(fmpq(4, 3)) / ln(3)" --got "0.26185950714291484"`).
- `ref_rows(text: str, unit: calc_native.AngleUnit, digits: int, beside: tuple[ExtraCell, ...] = (), got: str | None = None) -> list[Row]`:
  - Runs inside `with ctx.workdps(digits):`, calling `eval_flint(text, unit, digits)`.
  - When `got is not None`: resolves `(got_type, got_val) = infer_got_type(got)`, computes `result = measure_value(got_type, got_val, reference, digits)`, and builds `got_cells = (ExtraCell(Column.GOT, got), ExtraCell(Column.ERROR, result.error))` attached to BOTH status rows (`not finite`, `wide_zero`) and normal rows (so `probe ref "sqrt(2)**2 - 2" --got "4.440892098500626e-16"` still reports `off by 4.44e-16` and malformed `--got` never silently passes).
  - Handles `not finite`, `wide_zero` (certified `0.0` vs `reference too wide`), and normal `fmpq`/`acb` formatting via `format_ref(reference, digits)` and `_double_text(reference, digits)`.
- `run(options: Options) -> int`:
  - Reads inputs via `read_inputs(options)` (so `@NAME` expands parenthesized as `(expr)`, preserving operator precedence in Python expressions such as `2 * @A`).
  - If `options.got is not None and len(inputs) != 1`: raises `ProbeError("--got takes exactly one input expression")`.
  - Formats each input (catching `ProbeError` into `probe_error_row` for batch safety, while letting `--got` arity errors raise before the loop) and prints `format_rows(rows), end=""`.

- [ ] **Step 3: Rewrite `scripts/probes/grade_cmd.py`**

Rewrite `scripts/probes/grade_cmd.py`:
- Add a clear usage docstring showing both 1-table (`probe grade out.txt --expected "fmpq(1, 3)"`) and 2-table (`probe grade old.txt new.txt [--expected EXPR]`) forms.
- Validate `1 <= len(options.inputs) <= 2` and call `check_single_stdin(options.inputs)` from `options.py`.
- When 1 table is given: require `options.expected is not None` (otherwise raise `ProbeError("grading one table requires --expected EXPR")`), run `grade_rows(tables[0], options.expected, options.unit, options.digits)`, and print `format_rows(...), end=""`.
- When 2 tables are given: print `compare(tables[0], tables[1], expected_expr=options.expected, unit=options.unit, digits=options.digits)`.

## Task 3: Restore `scripts/probe`, update `src_select.py` and `__main__.py`, and slim `options.py`

**Files:**
- Modify: `scripts/probe`
- Modify: `scripts/probes/src_select.py`
- Modify: `scripts/probes/__main__.py`
- Modify: `scripts/probes/options.py`

- [ ] **Step 1: Restore `scripts/probe` to the original 4-line launcher**

Restore `scripts/probe` to match `HEAD` exactly:
```bash
#!/usr/bin/env bash
# One case on one layer of TCalc at a time; docs/probe.md says which command answers which question.
root=$(cd "$(dirname "$0")/.." && pwd)
PYTHONPATH="$root/src:$root/scripts" exec "$root/.venv/bin/python" -m probes "$@"
```

- [ ] **Step 2: Update `scripts/probes/src_select.py` and `scripts/probes/__main__.py`**

In `scripts/probes/src_select.py`:
- Add `HELP_FLAGS = frozenset({"-h", "--help"})`.
- Add `has_help_flag(argv: Sequence[str]) -> bool`: returns `True` if `-h` or `--help` appears before `--`.
- Add `strip_src(argv: Sequence[str]) -> list[str]`: copies `argv` while removing complete `--src DIR` and `--src=DIR` occurrences before `--`, leaving everything from `--` onward untouched, and leaving `--src` untouched whenever it is at the end of `argv` or followed by `-h`/`--help`/`--` (so `eval --src -h` still prints help and `eval --src -- -1` never swallows `--`).
- Keep `extract_src`, `validate_src`, `_loaded_src`, and `apply_src` intact.

In `scripts/probes/__main__.py`:
- Check `if not has_help_flag(args): apply_src(args, REPO_SRC)` inside `try ... except SrcError`.
- Forward `strip_src(args)` to `run_cli(...)` so both `scripts/probe --src DIR eval 1/3` and `scripts/probe eval 1/3 --src DIR` work, and `scripts/probe eval --help --src /bad` prints help cleanly with exit 0.

- [ ] **Step 3: Slim and update `scripts/probes/options.py`**

Edit `scripts/probes/options.py`:
- Import `DEFAULT_DIGITS` from `probes.flint_ref` instead of `REF_DIGITS` from `probes.reference`.
- Remove `APP_ANGLE_UNIT` alias; use `START_ANGLE_UNIT` directly.
- Update `OptionKey(StrEnum)`:
  - Remove `REF` and `REF_DIGITS`.
  - Add `DIGITS = "digits"`, `GOT = "got"`, `EXPECTED = "expected"`, `ONLY = "only"`, `VS = "vs"`.
- Replace `FlagKind` (7 variants), `_default`, and the 42-line `_add_flag` with a compact strictly typed `Flag` dataclass (zero `# type: ignore`):
  ```python
  @dataclass(frozen=True)
  class Flag:
      flag: str
      help: str
      metavar: str
      parser: Callable[[str], object] = str
      default: object = None
      repeated: bool = False
  ```
  - `_add_flag` has only 2 branches: `if flag.repeated:` (`action="append"`, `default=[]`) else (`type=flag.parser`, `default=flag.default`).
  - `_layer_arg(text: str) -> Layer` validates `--only LAYER` against `Layer`, raising `argparse.ArgumentTypeError` on unknown layer names.
- Update `Options` dataclass fields to match `OptionKey` 1-to-1 (keeping the `assert {f.name for f in fields(Options)} == {str(key) for key in OPTION_SPECS}` invariant):
  - Replace `ref: bool` and `ref_digits: int` with `digits: int = DEFAULT_DIGITS`, `got: str | None = None`, `expected: str | None = None`, `only: Layer | None = None`, `vs: Path | None = None`.
- Update `add_arguments(parser, reads, *, inputs_help: str | None = None, inputs_metavar: str | None = None)` so commands like `grade` and `ref` can specify tailored positional help text without duplicating flag registration.
- Export `check_single_stdin(items: Sequence[str]) -> None` (used by `_raw_inputs` and `grade_cmd.py`).
- Centralize the empty-input check inside `read_inputs`:
  - After computing `result` (from `--test` or `_typed_inputs`), if `not result`: raise `ProbeError("no input: give INPUT..., - for stdin, or --test NODEID --field PATH")`.

## Task 4: Update `cli.py`, `eval_cmd.py`, `layers.py`, and remove redundant UI checks

**Files:**
- Modify: `scripts/probes/cli.py`
- Modify: `scripts/probes/eval_cmd.py`
- Modify: `scripts/probes/layers.py`
- Modify: `scripts/probes/editor.py`
- Modify: `scripts/probes/render.py`
- Modify: `scripts/probes/paint.py`
- Modify: `scripts/probes/shot.py`

- [ ] **Step 1: Update `scripts/probes/cli.py`**

Edit `scripts/probes/cli.py`:
- Keep `CommandName(StrEnum)` and exhaustive `match name:` lazy `_dispatch` with `assert_never`.
- Add optional `inputs_help: str | None = None` and `inputs_metavar: str | None = None` fields on `Command`.
- Update `COMMANDS`:
  - `EVAL`: `reads = READS_CASES | {OptionKey.UNIT, OptionKey.ONLY, OptionKey.VS}`, updated example (`scripts/probe eval "1/3" "(2) root (3)"`).
  - `LAYERS`: `reads = READS_CASES | {OptionKey.UNIT, OptionKey.ONLY, OptionKey.VS}`, updated example (`scripts/probe layers "2π" "(8)⌄(3)" --unit rad`).
  - `GRADE`: `reads = frozenset({OptionKey.INPUTS, OptionKey.EXPECTED, OptionKey.DIGITS, OptionKey.UNIT, OptionKey.SRC})`, `inputs_help = "one table to grade (with --expected) or two tables to compare; - reads stdin"`, `inputs_metavar = "FILE"`, example `scripts/probe grade old.txt new.txt`.
  - `REF`: `reads = READS_CASES | {OptionKey.DIGITS, OptionKey.UNIT, OptionKey.GOT}`, `inputs_help = "raw Python/python-flint expressions (e.g. fmpq(1, 3), exp(70)); - reads stdin"`, example `scripts/probe ref "fmpq(1, 3)" "exp(70)" --digits 30`.
- Remove unused `COMMANDS_BY_NAME` (dispatch uses `CommandName(raw_name)` directly).
- Remove duplicate command listing in `_parser()` epilog: let argparse render the subcommands table once (include `e.g. {command.example}` inside each subparser's `help` or `epilog`), and keep epilog strictly to `_aliases()` + `_call_forms()` + a short `--src` note.
- Exclude `Operation.POW` (`pow=^`) from `_aliases()` (`if op is not Operation.POW`), because `2 pow 3` is not valid infix syntax (`^` is in `a^{b}` / native probes).
- Pass `allow_abbrev=False` to both the top-level `argparse.ArgumentParser` and every `commands.add_parser(...)`.

- [ ] **Step 2: Update `scripts/probes/eval_cmd.py`**

Edit `scripts/probes/eval_cmd.py`:
- Add concise usage docstring showing `eval`, `--only`, `--vs`, and `--unit`.
- Remove `finish` import from `probes.grade` (and unused `ProbeError`/`probe_error_row` imports if no longer raised inside `_input_rows`); import `VALUE_LAYERS`, `filter_layer`, `run_vs`, and `validate_vs` from `probes.grade`.
- In `run(options)`:
  - Read `inputs = read_inputs(options)` once, and if `options.vs is not None`, call `vs_dir = validate_vs(options.vs)` up front BEFORE `offscreen_app()` or evaluation.
  - Compute `rows = filter_layer([row for one in inputs for row in _input_rows(editor, one, options)], options.only)`.
  - If `options.vs is not None`: print `run_vs("eval", [one.text for one in inputs], options.unit, options.only, vs_dir, rows)`.
  - Else: print `format_rows(rows), end=""`.

- [ ] **Step 3: Update `scripts/probes/layers.py`**

Edit `scripts/probes/layers.py`:
- Add concise usage docstring showing `layers`, `--only`, `--vs`, and `--unit`.
- Remove `finish` import, `NO_SPLIT` constant, and unused `ProbeError`/`probe_error_row` imports.
- Replace the `any(t.kind == TokenKind.Latex for t in tokens)` guard with `split = calc_native.structural_split(branch); if split is not None:` (verified empirically: `structural_split` is non-`None` for both top-level `Latex` tokens and `(\frac{1}{2},3)` `ParenSplit`), emitting `Layer.NODES` and `Layer.SPLIT` inside that block and deleting unreachable `NO_SPLIT`.
- Remove the unproven `try` blocks around `tokenize_string` and `shunting_yard` (verified empirically: malformed syntax fails at `Layer.BINDING`, not during tokenization or shunting yard), and keep `calc_native.clear_vars()` before `evaluate` and before `root_operands` (so an assignment like `A=2` in `evaluate` cannot leak into `root_operands`).
- Attach `one.beside` directly to `VALUE_LAYERS` rows in `_input_rows`.
- Validate `options.vs` up front via `validate_vs`, and add `--only` (`filter_layer`) and `--vs` (`run_vs("layers", ...)`) matching `eval_cmd.py`.

- [ ] **Step 4: Remove redundant empty-input checks in UI commands**

Edit:
- `scripts/probes/editor.py`: remove `if options.png is not None and not inputs: raise ProbeError(...)` (now unreachable because `read_inputs` raises on empty inputs).
- `scripts/probes/render.py`: remove `if options.png is not None and not inputs: raise ProbeError(...)` and unused `ProbeError` import.
- `scripts/probes/paint.py`: remove `if options.png is not None and not inputs: raise ProbeError(...)` (keep `ProbeError` for `_children`).
- `scripts/probes/shot.py`: remove `if not inputs: raise ProbeError("shot needs at least one input")` (keep `if options.png is None: raise ProbeError("shot needs --png FILE")`).

## Task 5: Write complete usage documentation and sync stale doc references

**Files:**
- Modify: `docs/probe.md`
- Modify: `docs/dev.md`
- Modify: `docs/superpowers/findings/probe-tools.md`

- [ ] **Step 1: Rewrite `docs/probe.md` with verified examples and clear usage structure**

Update `docs/probe.md` so a developer or AI agent can read it once and immediately use every command without guessing flags or syntax:
- **Quick decision guide ("Which command answers which question"):**
  - Wrong value -> `probe eval` (with `--only eval`), then `probe layers`, then `native_probe`.
  - Precision / expected value from `python-flint` -> `probe ref "EXPR" [--digits N] [--unit UNIT] [--got VALUE]`.
  - Compare two builds side by side -> `probe eval EXPR --vs /path/to/other/src [--only eval]` (one-shot) or `probe grade old.txt new.txt [--expected EXPR]`.
  - Grade a saved or piped table against an explicit reference -> `probe grade FILE --expected EXPR [--digits N] [--unit UNIT]`.
- **Standalone `probe ref` guide:**
  - Explicitly document that `probe ref` evaluates raw Python/`python-flint` expressions (no AST rewriting, no TCalc syntax): use `fmpq(1, 3)` for exact rationals, `arb("0.1")` for exact decimals, `pi`, `e`, `tau`, `phi`, `i`, trig helpers (`sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `polar` obeying `--unit`), and `acb` functions (`exp`, `ln`, `log10`, `sqrt`, `cbrt`, `gamma`, `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`). Note explicitly that `cbrt(-8)` returns the principal complex root (`acb(-8) ** fmpq(1, 3)`), not TCalc's real-first `-2`.
  - Document `--digits N` (passed directly to `ctx.workdps(N)`, default `80`, raising to e.g. `350` for `sin(pi)` or `1000` for `atanh(10**400 + i)`).
  - Document `--got VALUE` (single input, bare value or explicit `OperandKind` prefix `dbl:`/`big:`/`cx:`/`bigcx:`/`rat:`/`int:`).
- **`probe grade` and `--vs` guide:**
  - 1-table grading (`--expected EXPR`), 2-table all-layer comparison (`old.txt new.txt`), optional `--expected EXPR` for ulp histograms and `better`/`worse` counts, and one-shot `--vs DIR` + `--only LAYER` on `eval` and `layers`.
- **Fixes for previously stale docs:**
  - Document `--src DIR` works before or after `COMMAND`, and remove the stale bash worktree `.venv` fallback mention.
  - Note `paint` (like `editor` and `render`) takes `@NAME` ungrouped (`grouped=False`).
  - Show full 5-row `eval` example outputs (no silent truncation) and real, live-verified command outputs for every code block in the doc.
  - Update "Where each command lives and what it calls" to reflect `flint_ref.py`, deleted `reference.py`, updated `grade.py`/`grade_cmd.py`/`ref_cmd.py`, and `--only`/`--vs`.
- Follow repo Markdown rules strictly: English only, zero em dashes, zero `---` horizontal rules, no hard-wrapped paragraphs.

- [ ] **Step 2: Update stale `--ref` example in `docs/dev.md`**

Edit `docs/dev.md` line 53 to remove `--ref` from `scripts/probe eval "1/3" --ref` (replace with `scripts/probe eval "1/3"`).

- [ ] **Step 3: Update `docs/superpowers/findings/probe-tools.md`**

Update `docs/superpowers/findings/probe-tools.md`:
- Replace the stale `2026-12-03: Probe oracle architecture (scripts/probes/reference.py)` section (which still described `@_contract` / `@contract` and `reference.py`) with a `2026-12-04: Decoupled probe architecture` entry recording:
  - Why `reference.py` (Python RPN walker + `op_table()` mapping) was deleted (duplicated `eval.cpp`, drifted on sums/products/based-log, caused 8 crash/hang cases + 168 OverflowErrors).
  - Why `evaluate_traced` C++ binding was rejected (measuring 28 representative historical bug categories showed 28/28 are already observable through already-open e2e `calc_native` + `native_probe` / C++ unit tests; 0 missing layers met the >= 10 case threshold).
  - The round-2 numeric/UX bugs fixed during the decoupling (`bigreal_residual` Boost oracle-independence bug, `Fraction(Decimal)` hang on `1.3e+155657055180967490`, huge `fmpq` formatting cap, `-0.0` in `double_of`, zero-ref and outside-ball `off by`, `allow_abbrev=False`, `layers.py` `ParenSplit`, `__pycache__` symlink isolation).

## Task 6: Update tests and run full verification

**Files:**
- Modify: `tests/py/e2e/test_probes_e2e.py`
- Verify: `tests/py/e2e/ui/test_probes_ui.py`

- [ ] **Step 1: Update `tests/py/e2e/test_probes_e2e.py`**

Edit `tests/py/e2e/test_probes_e2e.py`:
- Remove imports from deleted `probes.reference` and removed `bigreal_residual` / `grade_of`.
- Delete tests of the deleted `reference.py` RPN walker and `OP_MEANINGS` table (`EXACT_CASES`, `BALL_CASES`, `test_expected_of_expression_*`, `test_oracle_op_coverage`, `test_oracle_agrees_with_native`, `test_oracle_neg_zero_imag_matches_native`, `test_bigreal_residual_*`, old `eval --ref` tests).
- Fix `test_probe_cli_src_flag`: skip `"__pycache__"` alongside `"__init__.py"` when symlinking `src/tcalc` entries into `alt_pkg`, and test both post-command (`layers "1/3" --src DIR`) and pre-command (`--src DIR layers "1/3"`).
- Add focused tests covering every Review Focus item and new behavior:
  - `flint_ref.py`: `eval_flint` on `fmpq(1, 3)`, `arb("0.1")`, `exp(70)`, `sin(30)` in `DEG`/`GRAD`, `atanh(10**400 + i)` at 30 vs 1000 digits, huge `fmpq(10**400)` scientific cap in `format_ref`, `sin(pi)` at 350 digits returning `0.0` (not `-0.0`), `finite_decimal_of("1.3e+155657055180967490")` bounded non-hanging parse, invalid syntax/bool raising `ProbeError`.
  - `probe ref`: batch inputs with an invalid expression producing `Layer.PROBE` while later inputs still run, `--digits N` running directly at `N` (e.g. `e**70` at `--digits 10` -> `no single double`, at `--digits 30` -> 30 digits), `--got VALUE` with bare values (`float`, `BigReal`, `Rational`, `int`, `complex`, `BigComplex`) and explicit `OperandKind` prefixes (`dbl:`, `big:`, `rat:`, `cx:`, `bigcx:`, `int:`), and `--got` rejecting multiple inputs.
  - `probe grade`:
    - Pure flint `_big_grade` catching Boost 1.90 `BigReal(1)/BigReal(3)` residual (`-3.33e-81`, NOT `0`).
    - Zero-ref and outside-ball near-zero error (`1.2246467991473532e-16` vs `0` and `4.440892098500626e-16` vs `sqrt(2)**2 - 2`) reporting `off by <residual>`.
    - 1-table `--expected EXPR` grading (and error when `--expected` is omitted on 1 table).
    - 2-table `compare(old, new)` across all layers: identical rows (`same`), value changes, type changes, value-to-error flips, unpaired rows, and `better`/`worse` + ulp histograms when `--expected EXPR` is supplied.
  - `eval` & `layers`:
    - `layers` showing `Layer.SPLIT` (`paren of 2 elements`) for `(\frac{1}{2},3)`.
    - `--only eval` / `--only binding` filtering.
    - `--vs DIR` one-shot two-build comparison (using a temporary symlinked `alt_src` or real subprocess).
  - CLI ergonomics:
    - `allow_abbrev=False` rejecting an actual flag prefix (`probe ref "fmpq(1, 3)" --dig 5` and `probe eval "1/3" --on eval`).
    - `--help` with invalid `--src /nonexistent` exiting 0 and printing help (both before and after command, plus `eval --src -h`).
    - Unified empty-input error across commands (`eval`, `layers`, `ref`, `editor`, `render`, `paint`, `shot`).
    - `--help` aliases excluding `pow=^`.
- Update stale `--ref` mock command strings in `tests/py/unit/test_agent_hooks.py` (lines 138, 145).

- [ ] **Step 2: Run full test, lint, typecheck, and doc-hygiene checks**

Run all checks from `/home/0x74h51n/Repos/calculator`:
```bash
PYTHONPATH=src:scripts .venv/bin/python -m pytest -p no:cacheprovider tests/py/e2e/test_probes_e2e.py tests/py/e2e/ui/test_probes_ui.py
.venv/bin/python -m ruff check --no-cache scripts/probes tests/py/e2e/test_probes_e2e.py tests/py/e2e/ui/test_probes_ui.py
.venv/bin/python -m ruff format --check scripts/probes tests/py/e2e/test_probes_e2e.py tests/py/e2e/ui/test_probes_ui.py
.venv/bin/python -m mypy --no-incremental --cache-dir=/dev/null
```
Verify:
- Zero test failures across both `test_probes_e2e.py` and `test_probes_ui.py`.
- Zero `ruff check` and `ruff format --check` issues.
- Zero `mypy` errors across all repo files, with zero `# type: ignore` in `scripts/probes/`.
- Zero changes under `src/native/` (`git diff --stat -- src/native/` empty).
- Every example command in `docs/probe.md` runs live and matches the documented output.
- Live `--vs` smoke check against the Boost 1.83 worktree (`wt183/src`) on `1/3` and `atanh(10^{400}+i)` confirms real two-build diffing works end to end.
