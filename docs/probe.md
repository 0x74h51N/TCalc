# Probe tools

Two commands look at one TCalc case on one layer at a time, so the first layer that goes wrong is seen instead of guessed: `scripts/probe` for the Python side, UI, standalone `python-flint` references, and table diffing; `scripts/native_probe` for the C++ layers without the binding. They hold no cases: a case comes from the command line, from stdin (`-`, one per line), or from a row of a test suite. Each prints the same aligned table, so any table can be piped into `scripts/probe grade`.

`scripts/probe` with no command lists its commands and tokenizer aliases; `scripts/native_probe` does the same. `COMMAND --help` gives a command's options and an example; abbreviated or unknown flags are rejected (`allow_abbrev=False`).

## Which command answers which question

- A wrong value: `probe eval` (add `--only eval` to hide editor/display/written/round-trip rows), then `probe layers` (the binding, then the last op alone), then `native_probe apply`, `native_probe promote`, and `native_probe kernel`. The first row that is wrong names the layer.
- A wrong type (a `float` where a `Rational` was expected): `native_probe promote`, which shows the operands after each of `apply`'s promotion steps.
- A mathematical reference value and nearest IEEE-754 double from `python-flint`: `probe ref "EXPR" [--digits N] [--unit UNIT] [--got VALUE]`.
- Measuring a saved or piped probe table against an explicit reference: `probe grade FILE --expected "EXPR" [--digits N] [--unit UNIT]`.
- Comparing two builds side by side (for example an older Boost build in a worktree against the current build): one-shot `probe eval "EXPR" --vs /path/to/other/src [--only eval]` (also on `layers`), or save two tables using `--src /path/to/other/src` (before or after `COMMAND`) and run `probe grade old.txt new.txt [--expected "EXPR"]`.
- The same op on each arm (double, complex, BigReal, BigComplex, Rational, BigInt): `native_probe kernel --arms`.
- Boost's own result, with TCalc bypassed: `native_probe boost`, after adding the function's row to `kBoostRows` in `src/native/tools/probe/boost_table.cpp`.
- A wrong render: `probe render` (the result line), `probe paint` (a history item in math mode).
- A misplaced cursor or a key that does the wrong thing: `probe editor` with `--step`.
- How it looks: `probe shot`, and `--png` on `editor`, `render`, and `paint`.
- One native test case: `native_tests --case ID`.

## Reading a row

Every table has the columns `input`, `layer`, `type`, and `value`, followed by any extra columns its rows carry. `input` is what the layer read: the expression after `@NAME` definitions are substituted, or the op and its operands as they are held. `type` is the Python type name (`int`, `float`, `complex`, `Rational`, `BigReal`, `BigComplex`, `BigInt`, `Collection`), `python-flint`'s (`fmpq`, `acb`) on `probe ref`, `str` for text, or the error's class. A value row carries a `unit` column naming the angle unit it was computed in (`--unit`, default `DEG`, the app's start unit).

```
$ scripts/probe eval "1/3" "sin(30)"
input                   layer       type      value                           unit
1/3                     editor      str       1 ÷ 3
1 ÷ 3                   eval        Rational  1/3                             DEG
1 ÷ 3                   display     str       0.33333333333333333333
1 ÷ 3                   written     str       0.33333333333333333333
0.33333333333333333333  round trip  str       BigReal 0.33333333333333333333
sin(30)                 editor      str       sin(30)
sin(30)                 eval        Rational  1/2                             DEG
sin(30)                 display     str       0.5
sin(30)                 written     str       0.5
0.5                     round trip  str       same
```

## scripts/probe

- `eval INPUT... [--only LAYER] [--vs DIR] [--unit UNIT]`: runs the case through the whole Python path as the app evaluates it: editor text, evaluated value, display text, written text, and round trip. `--only LAYER` filters the output to one layer (e.g. `--only eval`). `--vs DIR` runs the same inputs against another build's `src/` directory and prints the diff directly.
- `layers INPUT... [--only LAYER] [--vs DIR] [--unit UNIT]`: tokens, flat text, RPN, render tree (`nodes` and `split` whenever `structural_split` is non-empty, including both LaTeX forms and `ParenSplit` like `(\frac{1}{2},3)`), binding, and the last op alone through `calc_native.apply` with its operands in the typed form `native_probe` reads. The op alone skips token-level exact rules, so `sin(π)` with `--unit RAD` is `Rational 0/1` on `binding` and `1.2246467991473532e-16` on `apply`: that split is the exact rule, not a bug.
- `ref EXPR... [--digits N] [--unit UNIT] [--got VALUE]`: standalone `python-flint` reference evaluator (see below). Does not invoke TCalc's parser or evaluator.
- `grade FILE [FILE] [--expected EXPR] [--digits N] [--unit UNIT]`: with one table and `--expected EXPR`, grades every value-layer row against the `python-flint` reference (`ulps` for `float`/`complex`, `off by` on zero references or strictly outside a wide ball, `exact` or `off by` for `int`/`Rational`, pure flint `residual` and relative error for `BigReal`/`BigComplex`). With two tables, compares every layer present (`same`, `changed`, `unpaired`, including type changes and value/error flips); adding `--expected EXPR` also prints `old`/`new` ulp histograms and `better`/`worse` counts.
- `editor TEXT... --step STEP...`: types the text in the app's editor, then applies each step (`left`, `right`, `up`, `down`, `bs`, `key:NAME` for an `Operation` member name such as `key:SQRT`, `text:TEXT`): prints the widget tree and cursor `|` after each step.
- `render TEXT...`: renders the text read-only as the result line renders it, printing the widget tree and any swallowed renderer exceptions as `log` rows.
- `paint TEXT...`: prints the painter's layout boxes for a history item in math mode, depth first: `x y w h above below`.
- `shot TEXT... --png FILE`: opens the whole window with the text typed in at `--size WxH` and `--theme NAME`, prints editor and result text, and writes a PNG.

To probe an alternate native build (such as a Boost 1.83 worktree), pass `--src /path/to/worktree/src` either before or after `COMMAND` on any `scripts/probe` command (`scripts/probe --src DIR eval "1/3"` and `scripts/probe eval "1/3" --src DIR` both work). `src_select.py` requires an existing directory containing both a compatible built `calc_native` extension and a `tcalc` package and removes existing `tcalc`/`calc_native` paths from `sys.path` before importing either (never silently falling back to the main repository).

The window commands run offscreen on settings and history of a temporary folder; the app's own settings and history are not read or written.

### Standalone `probe ref` expressions

`probe ref` evaluates raw Python/`python-flint` expressions directly inside `with ctx.workdps(digits):` (using a restricted AST walker with zero Python `eval()` and zero literal rewriting). Write `fmpq(1, 3)` for exact rationals and `arb("0.1")` for exact decimals (bare `1/3` or `0.1` is standard 53-bit Python `float`).

Available names inside `probe ref` and `--expected`:

- Types and modules: `acb`, `arb`, `fmpq`, `fmpz`, `Fraction`, `Decimal`, `math`
- Constants (evaluated at working `--digits`): `pi`, `e`, `tau`, `phi`, `i`
- Angle trig (obeying `--unit`: `RAD`, `DEG`, `GRAD`; exact reduction for integer/rational multiples in `DEG`/`GRAD`): `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `polar`
- Math helpers (on `acb`): `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`, `exp`, `ln`, `log10`, `sqrt`, `cbrt`, `gamma` (note: `cbrt(-8)` returns the principal complex root `acb(-8) ** fmpq(1, 3)`, not TCalc's real-first `-2`)

`--digits N` (default `80`) sets `ctx.workdps(N)` directly without capping output width. Raise `--digits` when cancellation hides digits (for example `--digits 350` resolves `sin(pi)` to `double = 0.0`, and `--digits 1000` resolves `atanh(10**400 + i)`). Short exact fractions print as `p/q`; huge `fmpq` values longer than `digits + 2` characters switch to `digits`-place scientific notation so tables stay aligned.

Pass `--got VALUE` with a single input expression to measure a TCalc value against the reference in one command. `VALUE` can carry an explicit `OperandKind` prefix (`dbl:`, `big:`, `cx:`, `bigcx:`, `rat:`, `int:`, `bigint:`) or be a bare value (`i` -> `BigComplex`, `j` -> `complex`, `/` -> `Rational`, integer -> `int`, `0x...` or finite decimal with at most 17 significant digits -> `float`, longer or non-double-range decimal -> `BigReal`).

```
$ scripts/probe eval "atanh(10^{400}+i)" --unit rad --only eval
input                layer  type        value                                                                                                                                                               unit
atanh(10^{400} + i)  eval   BigComplex  9.9999999999999999999999999999999999999999999999999689735925451291183770277638095e-401+1.570796326794896619231321691639751442098584699687550743070630971799917647i  RAD

$ scripts/probe layers "(8)⌄(3)"
input          layer    type      value                            unit
(8)⌄(3)        tokens   str       Paren:(8)  Op:⌄:Root  Paren:(3)
(8)⌄(3)        flat     str       (8) ⌄ (3)
(8)⌄(3)        rpn      str       (8) (3) ⌄
(8)⌄(3)        binding  Rational  2/1                              DEG
(8)⌄(3)        written  str       2
⌄ int:8 int:3  apply    Rational  2/1                              DEG
⌄ int:8 int:3  written  str       2

$ scripts/probe ref "fmpq(1, 3)" "exp(70)" "exp(1000)" --unit rad --digits 30
input       layer  type  value                                 unit  double
fmpq(1, 3)  ref    fmpq  1/3                                   RAD   0.3333333333333333
exp(70)     ref    acb   2.51543867091916700626578117425e+30   RAD   2.515438670919167e+30
exp(1000)   ref    acb   1.97007111401704699388887935224e+434  RAD   not finite

$ scripts/probe ref "ln(fmpq(4, 3)) / ln(3)" --got "0.26185950714291484"
input                   layer  type  value                                                                               unit  double              got                  error
ln(fmpq(4, 3)) / ln(3)  ref    acb   0.26185950714291487419905422868552170859917128026376085574130988767737040276182961  DEG   0.2618595071429149  0.26185950714291484  1 ulp

$ scripts/probe editor "\frac{1}{2}" --step left --step text:7
input        layer   type  value                        plain
\frac{1}{2}  editor  str   '' Fraction<'1' ; '2|'> ''   \frac{1}{2}
left         editor  str   '' Fraction<'1' ; '|2'> ''   \frac{1}{2}
text:7       editor  str   '' Fraction<'1' ; '7|2'> ''  \frac{1}{72}
```

### Definitions

A value used in many inputs is defined once and named as `@NAME`; it is substituted in parentheses, so it binds as one operand (`editor`, `render`, and `paint` take it ungrouped as typed).

```
$ scripts/probe eval "@M + 1" --def "M=2^{62}"
input                layer       type     value                      unit
(2^{62}) + 1         editor      str      (2^{62}) + 1
(2^{62}) + 1         eval        BigReal  4611686018427387905        DEG
(2^{62}) + 1         display     str      4,611,686,018,427,387,905
(2^{62}) + 1         written     str      4611686018427387905
4611686018427387905  round trip  str      int 4611686018427387905
```

`--defs FILE` reads `NAME=EXPR` lines; `#` starts a comment.

### Cases from a test suite

`--test NODEID` takes the inputs from a parametrized test's rows instead of copying them by hand; `-k` selects rows as pytest does. Without `--field` the rows and their params are listed; with it, the named param (or its attribute, `case.expr`) is the input, and the row's other params print beside it as `test.` columns.

```
$ scripts/probe eval --test tests/py/e2e/test_eval_e2e.py -k "root-domain-complex" --field expr --only eval
input     layer  type     value  unit  test.expected_type  test.expected_value
(-4) ⌄ 2  eval   complex  2j     DEG   complex             (0.0, 2.0)
```

## scripts/native_probe

It builds itself on first use (`make native-probe`, after `make native-build` has configured the build tree).

- `literal TEXT... [--time N]`: what a number literal denotes (`literal_value`), read from the token `tokenize` gives, as the evaluator reads it; `--time` times the reading alone. Text that does not tokenize to one number (`-2i`, `i3`, `1.5e`) is a `probe` row.
- `apply OP OPERAND...`: one op on typed operands through `eval::apply`, as the evaluator calls it.
- `eval EXPR...`: `tokenize` and `evaluate`; `--no-closed-forms` sums and multiplies term by term.
- `tokens EXPR... [--time N]`: the tokens after `tokenize`, `normalize`, and `shunting_yard`; `--time` adds the median nanoseconds of `tokenize`, `normalize` and `shunting_yard` to their rows; the `shunting_yard` median includes its own `normalize`.
- `promote OP OPERAND...`: the operands after each of `apply`'s promotion steps.
- `kernel OP OPERAND... [--arms]`: the kernel alone, on operands of one arm the op has; `--arms` lifts them to each arm with `value.hpp`'s own lifts.
- `boost NAME TYPE ARG...`: a row of `kBoostRows` on `double`, `ldbl`, `dec50`, or `bin`; an unknown NAME lists the rows. `--time` times the whole row, its arguments read from text included.

`--time N` adds the median nanoseconds of N runs as an `ns` column. A case it cannot read prints a `probe` row, and the cases after it still run.

### Typed operands

An operand is `KIND:VALUE`, in the form `probe layers` prints, so an input row pastes back as arguments: `int:-5`, `dbl:0.1` or `dbl:0x1.999999999999ap-4` (hexadecimal is the double exactly), `rat:1/3`, `big:0.1`, `cx:RE,IM`, `bigcx:RE+IMi` (an imaginary part of one is written `i`, as `decimal_text` writes it: `bigcx:1e+20+i`, `bigcx:-i`), `bigint:18446744073709551616` (every digit, no exponent). A collection is printed as `list:[...]` but not read back. `--def NAME=KIND:VALUE` names one, used as `@NAME`.

```
$ scripts/native_probe apply root dbl:1e300 int:3 | scripts/probe grade - --expected "arb('1e300') ** fmpq(1, 3)"
input                               layer  type   value   unit  expected  error
⌄ dbl:0x1.7e43c8800759cp+996 int:3  apply  float  1e+100  DEG   1e+100    0 ulp

$ scripts/native_probe promote sqrt dbl:-4
input                        layer            type     value
√ dbl:-0x1.0000000000000p+2  in               float    -4.0
√ dbl:-0x1.0000000000000p+2  promote_big      float    -4.0
√ dbl:-0x1.0000000000000p+2  coerce           float    -4.0
√ dbl:-0x1.0000000000000p+2  promote_complex  complex  (-4+0j)
√ dbl:-0x1.0000000000000p+2  coerce           complex  (-4+0j)

$ scripts/native_probe tokens "2sin 30"
input    layer          type  value
2sin 30  tokenize       str   2  sin  30
2sin 30  normalize      str   2  ·  sin  30
2sin 30  shunting_yard  str   2  30  sin  ·
```

What `tokens` and `promote` do not show (the assignment peel, the real-first rewrite of a root, the past-int64 power before it) is in [probe-tools.md](superpowers/findings/probe-tools.md).

## native_tests --case

`src/native/build/native/native_tests --case ID -v` runs only the cases whose id starts with ID. The id is the path a failure line prints, its suite first; an id that matches no case fails with a message. The other suites still print their banners, with `0 PASSED`.

```
$ src/native/build/native/native_tests --case "unit test helpers :: print :: integer" -v
...
PASSED unit test helpers :: print :: integer EXPECT_EQ: printed(42) == "42"
...
```

## Where each command lives and what it calls

The Python commands are modules of `scripts/probes/`, launched by the 4-line door `scripts/probe` (`python -m probes` with `src` and `scripts` on `PYTHONPATH`). The native commands are functions of `src/native/tools/probe/main.cpp`, built as the CMake target `native_probe` and run by `scripts/native_probe`.

Python, by command:

- `eval`: `eval_cmd.py`. `Expression.set_plain_text` and `get_plain_text` (the editor's text), `tcalc.core.parser.tokenize`, `tcalc.core.native_eval.evaluate_branch`, `tcalc.ui.controller.utils.format_result`, plus `--only` filtering and `--vs` subprocess diffing via `vs.py`.
- `layers`: `layers.py`. `calc_native.tokenize_string`, `tokens_to_flat_text`, `shunting_yard`, `structural_split`, `build_math_nodes`, `evaluate`, `root_operands` and `apply` (the last op alone), `format_result`, plus `--only` and `--vs` via `vs.py`.
- `ref`: `ref_cmd.py` and `flint_ref.py`. Restricted AST evaluation of raw Python/`python-flint` expressions directly in `with ctx.workdps(digits):`, printing `fmpq`/`acb` values, certified nearest IEEE-754 doubles, and optional `--got VALUE` error measurements via `grade.measure_value`.
- `grade`: `grade_cmd.py`, `grade.py`, and `flint_ref.py`. Pure `python-flint` numeric grading (`measure_value`, `grade_rows`) with zero Boost calls, and all-layer table diffing (`compare`).
- `editor`: `editor.py`. A real `MainWindow` (`app.py`'s `app_window`), keys through `QTest` into the app's keyboard handler, `key:NAME` through `controller.handle_key` with the `Operation`, the tree from `tcalc.debug.snapshot_slot` (`tree.py`).
- `render`: `render.py`. An `ExpressionSlot` and `MathRender(read_only=True).render_node`, as the result line renders; swallowed exceptions read from the `tcalc.ui` logger.
- `paint`: `paint.py`. `MathPainter.paint_tree` with a history item's font, placed by `PaintCanvas.set_tree`.
- `shot`: `shot.py`. `MainWindow`, `set_plain_text`, the result label's text, `QWidget.grab`.

The shared frame: `__main__.py` and `cli.py` (typed `CommandName` registry and lazy dispatch), `rows.py` (the row, `CommandName`, `VALUE_LAYERS`, `filter_layer`, typed columns and value/operand texts via `match value:`, the table), `options.py` (compact typed `Flag` specs and shared input reading), `src_select.py` (validates and applies `--src DIR` before `tcalc`/`calc_native` import), `vs.py` (`--vs` two-build subprocess runner and shared emission), `flint_ref.py` (`python-flint` expression evaluation, formatting, and decimal parsing), `defs.py` (`@NAME`), `testcase.py` (`--test`, `--field`, through pytest's own collection), `tree.py` (widget tree formatting), `app.py` (the offscreen app isolated on a temporary folder, the styled app, the window, `--png`).

Native, by command (`main.cpp` unless named):

- `literal`: `eval::literal_value` (`lib/eval/pub/literal.hpp`).
- `apply`: `eval::apply` (`lib/eval/pub/eval.hpp`).
- `eval`: `parser::tokenize`, `eval::evaluate`, `eval::set_closed_forms_enabled`.
- `tokens`: `parser::tokenize`, `eval::normalize`, `eval::shunting_yard`, `parser::token_text`.
- `promote`: `eval::promote_big`, `eval::coerce`, `eval::promote_complex`, in `apply`'s order.
- `kernel`: `ops::kernel_of`, `ops::arms_of` (`lib/parser/pub/ops.hpp`); `--arms` lifts with `to_double`, `to_complex`, `to_big`, `to_big_complex`, `to_rational` (`lib/value.hpp`).
- `boost`: `boost_table.cpp`, Boost.Multiprecision called directly.

The shared frame is `frame.hpp`: typed operands (`parse_operand`), the value texts in the Python forms (`exact_text`, `value_text`, `operand_text`), the table (`print_rows`), `@NAME` (`substitute`), and the timing (`median_ns`).

## When no command answers the question

A question no command answers gets its command or option written into the frame and kept, not a throwaway script beside it:

- Python: a module in `scripts/probes/` with a `run(options)` that prints rows through `rows.format_rows`, a `CommandName` member and `Command` entry in `cli.py` with its dispatch arm, help, and example, a `Layer` member in `rows.py` for each new layer, an `OptionKey` and `Flag` in `options.py` only if no existing one fits.
- Native: a `run_*` function in `main.cpp` that returns rows, a `Command` row in `kCommands`, a `Flag` only if no existing one fits; a Boost function is a row of `kBoostRows`. A new layer name gets its `Layer` member in `rows.py`, so `probe grade` reads the table.
- Its line in this file: the command, where it lives, what it calls, and one example run with its real output.

A throwaway script is only for what the frame cannot reach, and the finding that used it says why.

## For an AI agent

- Read this file before writing any script or inline `python -c` to inspect a case or query Boost or `python-flint`; the command probably exists.
- Run the narrowest command first (`eval --only eval`, then `layers`), and paste the table with its command into the report: it is the evidence `docs/rules/ai/psychosis.md` asks for.
- Copy an input from a row, not by hand: a typed operand row pastes back into `native_probe` exactly, a double as its hexadecimal form; `list:` does not.
- Give the unit (`--unit`) whenever an angle is involved; every value row carries it.
- A test row is read with `--test` and `--field`, not retyped.
- The window commands never touch the user's settings or history; no command needs the real app running.
- Probe ops, precision, eval, literals, exact rules, and promotions without LaTeX (`(a)⌄(b)`, `√(a)`, `a/b`, never `\root`, `\sqrt`, `\frac`); only `Pow` in e2e expressions takes `a^{b}`, and native probes (`native_probe apply ^ ...`) take no LaTeX at all.
- A missing command is written into the frame and documented here, as the section above says, in the same change.
