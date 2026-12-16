# Preparing an iterated loop body once before the brute walk

2026-12-16, milestone "Iterated ops (Σ, Π)", branch `refactor/number-token-parts`. Follow-up to [the one-pass literal spec](2026-12-14-number-token-parts-design.md) and the baseline measurements in [literal-reading.md](../findings/literal-reading.md) and [literal-one-pass-vs-master.md](../findings/literal-one-pass-vs-master.md).

## Why

The one-pass `<charconv>` reader cut `literal_value` itself by `31%` to `86%` (`46 ns` for `0.5`, `26 ns` for `2.5e3`, `599 ns` for `0.1234567890123456789012` in Release microbenchmarks), reducing `Iterated Sum Literal Eval` ($20000$ steps, closed forms off) by `5.1%` to `10.5%` (`19.05` to `17.93 ms` on `simple`, `47.08` to `44.68 ms` on `medium`, `65.55` to `58.69 ms` on `complex`, `233.63` to `217.63 ms` on `heavy`, `232.13` to `219.33 ms` on `sick`).

Tracing `iterate` (`src/native/lib/eval/eval.cpp:921-978`) shows why per-step interpretation still runs on every step of the brute-force loop:

1. `normalize` (`eval.cpp:859-872`) wraps any iterated body of more than one token (even `0.5n` after implicit `OpId::Mul` insertion) in a single synthetic `ParenToken`. Because `shunting_yard` (`eval.cpp:1274-1276`) never descends into `ParenToken`, `LatexToken`, or `CallToken`, `const std::vector<Token> rpn = shunting_yard(body)` at `eval.cpp:942` only shunts a 1-token `[ParenToken]` vector and leaves every inner row unshunted.
2. On every one of the $20000$ steps, `eval_rpn` (`eval.cpp:1147-1152`) enters `walk_rpn`, hits that `ParenToken`, calls `eval_elements`, and re-enters `eval_row` (`normalize` + `shunt_normalized`), allocating new `std::vector<Token>` buffers and `std::vector<Value> stack` vectors while copying inner tokens: $1$ `shunting_yard` per step ($20000$ shunts) on `simple` (`0.5n`), $3$ per step ($60000$ shunts) on `medium` (`(0.5n^{2}+1.5n)`), and $7$ per step ($140000$ shunts) on `heavy` (`(3.14159n+1.5e-5)^{4}(2.71828n-2.5e3)^{4}`).
3. Every `TokenKind::Number` inside those inner rows calls `literal_value` again on every step ($20000$ times per literal, and $40000$ `BigReal` parses of `0.1234567890123456789012` on `sick`).
4. Every step writes `session_vars().set(var, Value{Rational(m)})` into `VarStore`'s `std::unordered_map<std::string, Value>`, and every `CharToken` read constructs `std::string(1, ch)` and hashes into `session_vars().get(...)`.

## Goals, non-goals, and anti-goals

### Goals

- In a brute-force loop (after the `first > last` early return and after `try_closed_form` declines), shunt each inner row of the body once, filled by the walk itself on the first step that reaches it: `walk_rpn`, `eval_elements`, `eval_latex`, `eval_call`, `eval_op` and `exact.cpp` stay the only walk over the body.
- Eliminate per-step `normalize` / `shunt_normalized` vector allocations across `ParenToken`, `LatexToken`, and `CallToken` sub-rows.
- Preserve exact evaluation semantics, value arms, promotion rules, exact token/latex/call identities (`\sum_{n=1}^{3} mod(10^{n+80},7)` in `tests/py/e2e/test_eval_e2e.py:1535`, `e^{x}`, `(e)⌄(n)`, `10^{log(n)}`, `log_{2}(2^{n})`, RAD `sin(n*π/6)`), `kDeadlineCheckStride`, loop variable restoration on normal return or throw, and left-to-right RPN error order.

### Non-goals

- Changing `tokenize`, `parser::Token`, `NumberToken`, `TokensBranch`, UI rendering, history pickling, or Python code.
- Changing `try_closed_form` (`src/native/lib/eval/closed_forms.cpp`), which already runs in $O(1)$ before the brute loop on `rpn`.
- Folding compound variable-free sub-rows (`1/3`, `2^{10}`) into one value before the loop: their rows are shunted once like any other, without adding variable-dependency or shadowing analysis.
- Changing `Rational` overflow exception-unwinding inside `apply` (`eval.cpp:512-513`, where `(3.14159n+1.5e-5)^{4}` overflows `int64` denominator and throws/catches `CalculatorError` on every step) or changing `apply`'s `std::vector<Value>` parameter signature across `ops.hpp` and the math kernels.
- Changing `VarStore` (`src/native/lib/eval/pub/varstore.hpp`): `std::string(1, ch)` fits libstdc++'s small string buffer and `vars_[name] = v` on an existing key allocates nothing, so a `std::string_view` lookup has no allocation to remove.
- Recycling `walk_rpn`'s operand stacks: a pool on top of the ceiling moved the ten bodies by `-2.8%` to `+2.7%`, inside the baseline's own spread ([iterated-body-preparation.md](../findings/iterated-body-preparation.md)).
- Reading each literal once: a second table, keyed by the `NumberToken`'s address and filled in `walk_rpn`'s `Number` arm, would add a few percent on top of the rows on bodies with decimal literals, for a second address-keyed cache on the path every number takes. Not taken (human agent, 2026-12-16); the trade-off is in [iterated-body-preparation.md](../findings/iterated-body-preparation.md).

### Anti-goals

- Duplicating `walk_rpn`, `eval_elements`, `eval_latex`, `eval_call`, `eval_op`, `apply`, or `exact.cpp` rules in a second evaluator, a second body shape, or a second walk that finds the rows ahead of the loop.
- An `if` or a ternary that no test or measurement shows is needed, and a loop on every step that only checks what a test never sees go wrong.
- Slowing down single-shot non-iterated expressions (`Calc Eval`), empty-range sums (`\sum_{n=5}^{1} ...`), or closed-form polynomial sums (`Iterated Sum Closed`).

## Approaches and decision

- **Approach A (flat RPN step lowering for `iterate`): Rejected.** Lowering the body into a second flat instruction representation for the brute loop while every other path keeps the token tree forces the body to live in two shapes whose rules (`walk_rpn` token dispatch, `euler_slots`, `latex_operands` missing-side defaults, operator arity checks, exact rules, and nested sums) must be kept aligned in both places. A flat token model was previously tried across the evaluator and render path and rejected on 2026-09-09 by measurement (`0.03 ms` saved out of a `0.23 ms` evaluation of `paren_sick`, against about `103 ms` for widget render, where the tree was still needed and the single-eval cost sat in `normalize`, `shunt_normalized`, and per-row operand stack allocations rather than the shunt walk itself).
- **Approach B (the recursive walk over rows shunted once, local to `iterate`): Chosen (human agent, 2026-12-16).** The token tree stays as `tokenize` builds it, the existing recursive evaluator walks it at every step, and closed-form bodies and evaluations outside `iterate` stay unchanged. Three ways of filling the tables were built:
  - **B1, a preparation walk before the loop (`PreparedScope`, `prepare_row`, `prepare_rpn`): Rejected (human agent, 2026-12-16).** It was built and measured (the ten bodies `+0.8%` to `-22.2%`), but its walk does the evaluator's work a second time: it repeats `walk_rpn`'s arms (the bare infix lookahead, the iterated body token, the log script and value, the LaTeX sides, the paren elements and call arguments), and the rows `exact.cpp` cuts out of a raw row were misses it had to list.
  - **B2, fill on first use with a content check on every hit:** right on every case, and as fast as B1 on rows, but every hit compares the row's tokens with a stored copy, a loop on every step that only `trig_arg_phi`'s temporaries need.
  - **B3, fill on first use with the tables off while `try_closed_form` runs: Chosen.** No check on a hit and no stored copy; the one place that walks a row it frees runs with no tables. It follows the human agent's rule that no branch and no loop goes in without a test that needs it (2026-12-16).
- **Approach C (cached `Value` or pre-shunted vectors inside `parser::Token` in `pub/parser.hpp`): Rejected.** Pollutes `parser::Token` with evaluator state and widens every token across `tokenize`, UI `MathNode` rendering, `tokens_to_text`, pybind11 bindings, and `history.dat` pickling.

## Design (Approach B3)

Line numbers are those of `b4a2017`.

### The tables and their scope

- `LoopTables`, in `eval.cpp`'s anonymous namespace: `rows`, an `std::unordered_map` from a row key (`std::pair<const Token *, std::size_t>`, where the row's tokens start and how many, hashed with `boost::hash`) to the row's shunted `std::vector<Token>`. An `std::unordered_map` never moves a stored value, so a span into a stored row stays valid while the tables live; no arena is needed.
- `loop_tables()`: a function-local `static` pointer to the running loop's tables, `nullptr` outside a brute loop, as `session_vars()` and `budget_ms()` are: evaluations run one at a time, and a `thread_local` read in the Python module is a call into glibc (`_dl_tlsdesc_dynamic_xsavec`) that made `Iterated Sum Closed` `+4.7%` to `+9.0%` slower ([iterated-body-preparation.md](../findings/iterated-body-preparation.md)).
- `TablesScope`: an RAII scope that points `loop_tables()` at the tables it is given and back at the prior pointer on exit, on normal return or exception (`std::exchange`, no branch).
- `iterate` (`eval.cpp:921-978`) takes its RPN from `rpn_of(body, scratch)`, so an inner loop's body is shunted once in the outer loop's tables. It runs `try_closed_form` under `TablesScope(nullptr)`; when that declines, it builds its own `LoopTables` and arms them with a `TablesScope` before the loop. Every loop owns its tables, an inner loop's for one step of the outer loop; sharing the outer's would need a branch, and not sharing costs nothing measurable: Task 3's Release run puts an inner range of one step at `-3.6%` to `-6.7%` against `b4a2017`, and inner ranges of 10 and 100 at `-11.0%` to `-12.2%` ([iterated-body-preparation.md](../findings/iterated-body-preparation.md)). The spike that also stored literals had put the one-step range at `+1.9%` to `+3.5%`.

### Why the tables are off while `try_closed_form` runs

`trig_arg_phi` (`closed_forms.cpp:329-344`) shunts the trig argument into a local vector and walks it; the next inner sum's local vector can take the same address, and a table keyed by that address hands back the first one's row. With the tables on there, `\sum_{n=1}^{3} (\sum_{m=1}^{4} sin((m+1)/2)+\sum_{m=1}^{4} cos((m+2)/3))` in `RAD` gives `9.430513157357542` for `10.831215110853602`; the spike's literal table, not taken, also gave `19.900492509162724` for `16.173424387386035` on `\sum_{n=1}^{3} (max(n,2)+\sum_{m=1}^{4} sin(0.5m)+\sum_{m=1}^{4} cos(1.5m))`. It is the only code in `src/native/lib/eval/` that walks a row it frees: the other `shunting_yard` results in `closed_forms.cpp` go to `classify_walk`, which reads tokens without evaluating them, and `exact.cpp` builds no token vector.

### Fill on first use

The evaluator reads the table at one point, and nothing else changes:

- `rpn_of(tokens, scratch)`, declared in `eval/internal/helpers.hpp` and used by `eval_row` (`eval.cpp:1278-1283`, after its `DeadlineScope`) and `trig_from_tokens` (`exact.cpp:665`): with no tables, `shunting_yard(tokens)` into `scratch`; else the stored row for `(tokens.data(), tokens.size())`, or `shunting_yard(tokens)` stored and returned. `trig_from_tokens` taking it is measured: `\sum_{n=1}^{20000} sin((n+1)/2)` in `RAD` is `5%` to `7%` slower without it.

A row is stored only after `shunting_yard` returns, so one that throws stores nothing and throws again where the walk next reaches it, in left-to-right RPN order. Every row `exact.cpp` evaluates is a span into the body's tokens, so it is stored on first use like any other.

Each branch and what needs it: the null check in `rpn_of` is taken by every evaluation outside a brute loop; the lookup is the gain itself; the scope off around `try_closed_form` is needed by the two rows above.

## Measurements and verification

### C++ probe breakdown (before the tables are written)

Before the tables are written (the plan's first task), measure each phase directly in Release mode using `scripts/native_probe` linked to `calc_core` (avoiding Python binding overhead):

1. Extend `native_probe tokens --time N` (`src/native/tools/probe/main.cpp:482-500`) so `normalize` and `shunting_yard` rows carry `ns` medians alongside `tokenize`.
2. Measure `normalize` and `shunting_yard` on the inner rows of `_LITERAL_BODIES`, `literal_value` via `native_probe literal --time`, kernel/promotion cost (including overflowing `Rational` `^` on `heavy`) via `native_probe apply --time`, and full brute-force evaluation via `native_probe eval --no-closed-forms --time`.
3. Record the commands and numbers in [iterated-body-preparation.md](../findings/iterated-body-preparation.md) to settle whether `stack` vector recycling pays off alongside rows shunted once and literals read once.

### Correctness cases

Each new path runs with closed forms disabled in `src/native/tests/unit/test_eval.cpp` against the brute-loop result on master and `tests/py/e2e/test_eval_e2e.py`:

- Calls in a loop body: single-argument (`\sum_{n=1}^{2} sin(90*n)` in `DEG`, `Rational(1)`) and multi-argument (`\sum_{n=1}^{5} max(0.5n, 1.5)`, `9.0`).
- Collections in a loop body: list reduction (`\sum_{n=1}^{4} mean([0.5n, 1.5])`, `5.5`) and point construction hitting `add`'s rejection (`\sum_{n=1}^{3} (0.5n, 1.5)`, `"unsupported operand type for add"`).
- Nested iterated ops: `\sum_{n=1}^{4} \sum_{m=1}^{3} (0.5n + 1.5m)` (`Rational(51)`), shadowed variable `\sum_{n=1}^{2} \sum_{n=1}^{3} (0.5n)` (`Rational(6)`), inner empty range `\sum_{n=1}^{3} \sum_{m=5}^{2} (0.5n + m)` (`Rational(0)`), and loop-variable restoration when an inner or outer body throws.
- Closed-form inner sums inside a brute outer body, whose `trig_arg_phi` walks a temporary row on every outer step, in `RAD`: `\sum_{n=1}^{3} (max(n,2)+\sum_{m=1}^{4} sin(0.5m)+\sum_{m=1}^{4} cos(1.5m))` is `16.173424387386035` (the spike's literal table, not taken, gave `19.900492509162724` at a reused address) and `\sum_{n=1}^{3} (\sum_{m=1}^{4} sin((m+1)/2)+\sum_{m=1}^{4} cos((m+2)/3))` is `10.831215110853602` (a row at a reused address gives `9.430513157357542`), [iterated-body-preparation.md](../findings/iterated-body-preparation.md).
- Malformed and throwing rows in a loop body: `\sum_{n=1}^{3} (n +)` (`kPopOperand`), `\sum_{n=1}^{3} (1 + ())` (`kEmptyPoint`), `\sum_{n=1}^{3} [0.5n, ]` (`kEmptyElement`), and left-to-right error order on `\sum_{n=1}^{3} (u + 1e99999999999999999999)` (`"undefined variable u"` before out-of-range literal `"Undefined"`).
- Exact rules in a loop body: call and bare-infix token rules (`\sum_{n=1}^{3} (n * sin(π))` and `\sum_{n=1}^{3} (n * sin π)` in `RAD`, `Rational(0)`), call rule (`\sum_{n=1}^{3} mod(10^{n+80}, 7)`, `BigReal("15")`), and LaTeX / Euler-`e` rules (`\sum_{n=1}^{3} 10^{log(0.5n)}` -> `Rational(3)`, `\sum_{n=1}^{3} log_{2}(2^{n})` -> `Rational(6)`, `\sum_{n=1}^{1} ((e)⌄(1/1000) - e^{1000})` -> `BigReal("0")`).

### Benchmarks (Release build, after implementation)

Run only the groups the change can move, one after the other: `scripts/native_probe eval ... --no-closed-forms --time`, `tests/benchmark/perf/test_iterated_pipeline.py` (`Iterated Sum Literal Eval`, `Iterated Sum Literal`, `Iterated Sum Brute`, and `Iterated Sum Closed` as a regression check), and `tests/benchmark/perf/test_calc_pipeline.py` (`Calc Eval` regression check), recording results in `docs/superpowers/findings/`. The rest of the benchmark suite (UI, render, history, tokenize) does not reach this change and is not run.
