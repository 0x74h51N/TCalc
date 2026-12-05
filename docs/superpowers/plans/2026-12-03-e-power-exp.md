# A power of e through exp Implementation Plan

> **For agentic workers:** Execute this plan inline (Native) task-by-task in the current session. Do not spawn subagents unless the human agent explicitly asks (`docs/rules/ai/subagents.md`). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every power and root of `e` (`e^{x}`, `(e)⌄(n)` in both flat binary and keypad latex form, `e²`, `e³`, `e⁻¹`, `√e` / `sqrt(e)`, `³√e` / `cbrt(e)`) evaluates through `exp` instead of raising the double `e`, and wrapped bases keep their exact log-inverse and log-of-power identities for both implicit (`(e)^{ln(5)}`, `(10)^{log(5)}`) and explicit (`(e)^{log_{e}(5)}`, `(10)^{log_{10}(5)}`, `log_{(e)}(e^{5})`, `log_{e}((e)^{5})`, `log_{(2)}(2^{62})`) bases (#241, Milestone: First release).

**Architecture:** `src/native/lib/eval/internal/exact.hpp` and `src/native/lib/eval/exact.cpp` expose `is_euler_e` and `exp_of_root`, unwrap parens in `log_of_base`, `same_row` (with `!a.empty()`) and `log_subscript`, decline an empty exponent in `log_of_power`, extend Pow's latex rule (`pow_of_log` first, then `pow_of_e`), add Root's latex rule (`root_of_e`), and add one templated token rule `exp_const_power<Num, Den>` for Sqr, Cube, Recip, Sqrt and Cbrt using existing constants (`kSquare`, `kCube`, `ops::kReciprocal`). `walk_rpn` in `src/native/lib/eval/eval.cpp` tracks structurally-`e` operand slots in a local `euler_slots` vector (unallocated on non-`e` rows) so flat binary `OpId::Root` routes directly to `exact::exp_of_root` before `e` becomes a double. No new C++ files or layers are added.

**Tech Stack:** C++20 native core (`src/native/lib/eval`), native unit tests (`src/native/tests/unit/test_eval.cpp`), pytest e2e (`tests/py/e2e/test_eval_e2e.py`).

**Spec:** `docs/superpowers/specs/2026-12-02-e-power-exp-design.md`. Findings: `docs/superpowers/findings/e-power.md`.

## Global Constraints

- One predicate for `e`: `exact::is_euler_e(std::span<const parser::Token> row)` peels wrapping parens with `unwrap_paren` and checks `ConstId::EulerNumber`. `log_of_base` calls `unwrap_paren(row)` once at entry and reuses `is_euler_e(row)`. `same_row` unwraps both spans with `unwrap_paren` and requires `!a.empty()`, so a paren of other than one element (which `unwrap_paren` returns empty) matches no base and keeps its own error (`(x,2)^{log_{(3,4)}(5)}`: undefined variable x; `()^{log_{(1,2)}(5)}`: empty Point). `log_subscript` unwraps its row as `log_argument` does, or `(10)^{(log_{2}(5))}` reads `log_{2}` as the implicit base ten and gives `5`, and `log_of_power` declines an empty exponent, which `eval_row` cannot evaluate (`log_{(2)}(2^{})` is `0`).
- One route to the value: `apply(c, OpId::Exp, args_of(std::move(exponent)), unit)`, where `args_of`, moved from `eval.cpp`'s anonymous namespace into a new `src/native/lib/eval/internal/helpers.hpp` so `exact.cpp` reaches it (`code.md`: a layer's helpers go in its `internal/helpers.hpp`), moves its operands into a `std::vector<Value>` (never braced-init `{std::move(v)}`, which copies through `std::initializer_list<Value>`). Arm selection, double retry, range promotion and error messages stay in `apply`; the rules restate none of them.
- `exp_of_root(Value degree, const Calculator &c, Calculator::AngleUnit unit)` takes `degree` by value so both `root_of_e` and `walk_rpn` move into it with zero copies.
- Use existing constants (`kSquare`, `kCube` from `types.hpp`; `ops::kReciprocal` and `ops::kBinaryOperands` from `parser/pub/ops.hpp`). No bare magic numbers, no `NOLINT`, no C-style casts, `-Wconversion` clean.
- Flat op forms only in all op, eval, precision and probe tests (no `\root`, `\sqrt` or `\frac`; only `Pow` uses `e^{x}` in e2e expressions). The native unit test for keypad `LatexKind::Root` builds `Token{TokenKind::Latex, tcalc::parser::LatexToken{tcalc::parser::LatexKind::Root, OpId::Root, ...}}` directly using `Co`, `N`, `Op_` from `test_tokens` with no LaTeX string.
- `euler_slots` invariant in `walk_rpn`: in `TokenKind::Const`, record `stack.size()` before pushing `e`; in `TokenKind::Paren` (when `paren.has_open`), evaluate `Value v = eval_elements(...)` first, then record `stack.size()` if `exact::is_euler_e(rpn.subspan(i, 1))` and call `stack.push_back(std::move(v))` so `euler_slots` stays lock-stepped with `stack`. After any non-intercepted `eval_op` pops operands and BEFORE `stack.push_back(std::move(result))`, trim entries `>= stack.size()` so an op replacing slot 0 (such as `e!⌄3`) cannot leave a stale `e` slot behind.
- Empty exponent or degree in a latex token declines (`exponent.empty()` / `degree.empty()`), so `latex_operands` keeps its `0` / `2` defaults (`e^{}` -> `1.0`, keypad empty-degree root -> `√e`).
- Test structure rules (`docs/rules/ai/tests.md`): group native string-input eval cases into `std::vector<EvalCase>` and error-message checks into `MsgCase`; use a `@dataclass(frozen=True)` row type for the multi-field BigReal/BigComplex e2e test (matching `RootCase`); date pinned values (`2026-12-03`).
- BigReal/BigComplex e2e comparison precision and bounds: use `Context(prec=100, Emax=MAX_EMAX, Emin=MIN_EMIN)` inside `localcontext` (default `Emax=999999` overflows on `e^{10^{7}}` whose exponent is `+4,342,944`), use `abs(want)` on the RHS (for negative imaginary parts like `e^{9007199254740993i}`), scan backwards stopping before index `0` in `_split_bigcomplex_text`, and calibrate every bound on Boost 1.90 (the CMake floor and CI since c1ecc2d), measured in Task 1 Step 1, staying 25+ orders of magnitude tighter than the broken double-`e` path.
- Zero failures expected locally and in CI: `make native-test` and `pytest tests/py/e2e/test_eval_e2e.py` both pass with 0 failures on `master`. Never brush off a failing test as a Boost baseline issue.
- No em dashes, no horizontal rules (`---`) and no hard-wrapped paragraphs in Markdown.
- Every bug case is proven red before the fix and green after. Run `make native-build` after every C++ edit; never run `clang-tidy`. Run `make cpp-format` and `make py-lint-fix` before commits. Never commit without human approval: show the diff first and stage files by name.

## Baseline

- [ ] **Before Task 1:** on the current build, measure one run each with `scripts/native_probe eval FORM --unit RAD --time 20001` (use `--time 2001` for `e^{1000}` if needed):
  - `e` rows: `e^{70}`, `e^{1000}`, `e²`, `³√e`, `(e)⌄(3)`, `√(e)`
  - non-`e` rows: `2^{70}`, `2²`, `³√2`, `√2`, `(2)⌄(3)`
  Keep the median ns values for the before/after table in Task 3.

## Review Focus

- **Stale `euler_slots` after `eval_op`:** `e!⌄3` replaces slot 0 (`e`) with `e!` before `Root` runs; trimming `euler_slots` after `eval_op` pops and before pushing `result` ensures `e!⌄3` computes `(e!)^(1/3)` (`1.6211794079207502`), not `exp(1/3)`. Likewise `e + 2⌄3` computes `e + 2^(1/3)` (`3.978202878353918`) without consuming slot 0 (tested in Task 2 native tests).
- **Chained and self-degree flat roots:** `e⌄e⌄2` (`rpn: e e 2 ⌄ ⌄`) and `e⌄e` (`rpn: e e ⌄`) put `e` in both base and degree slots; trimming entries `>= stack.size() - ops::kBinaryOperands` while checking `== stack.size() - ops::kBinaryOperands` handles both cleanly without corrupting outer `e` slots (tested in Task 2 native and e2e tests).
- **Collection error naming `exp`:** `exp_of_root` checks `std::holds_alternative<Collection>(degree)` before calling `OpId::Div`, so `(e)⌄([1, 2])` raises `unsupported operand type for exp`, never `div` or `root` (tested in Task 1 and Task 2).
- **Empty latex sides and empty parens:** `e^{}` and keypad `LatexKind::Root` with empty degree both decline and fall through to `latex_operands` (`1.0` and `√e`), never evaluating an empty token span; `same_row` checks `!a.empty()` so `(x,2)^{log_{(3,4)}(5)}` and `()^{log_{(1,2)}(5)}` keep their base's own error, and `log_of_power` declines `log_{(2)}(2^{})` (tested in Task 1).
- **Non-`e` bases, wrapped bases and identity priority:** `(-e)^{2}` declines (`7.3890560989306495`, 1 ulp) because its base row is `(-e)`, not `e`; `pow_of_log` runs before `pow_of_e`; `unwrap_paren` in `log_of_base`, `same_row` and `is_euler_e` handles `(e)²`, `((e))³`, `cbrt((e))`, `(e)^{ln(5)}`, `(10)^{log(5)}`, `(e)^{log_{e}(5)}`, `(10)^{log_{10}(5)}`, `log_{(e)}(e^{5})`, `log_{e}((e)^{5})` and `log_{(2)}(2^{62})` symmetrically (tested in Task 1).
- **BigReal/BigComplex harness traps:** `e^{10^{7}}` overflows default `Decimal` `Emax=999999`, `e^{9007199254740993i}` has a negative imaginary part requiring `abs(want)` on RHS, `e^{-10^{20}}` must be checked by `Decimal` equality in `test_bigreal_exact_results` (not `"0" in str(out)`), and every bound is measured on Boost 1.90, not copied from the Boost 1.83 rows in the findings (tested in Task 1).

### Task 1: Exact rules for powers, unary/postfix ops, latex root of `e` and wrapped log bases

**Files:**
- Modify: `src/native/lib/eval/internal/exact.hpp`
- Modify: `src/native/lib/eval/exact.cpp`
- Test: `src/native/tests/unit/test_eval.cpp`
- Test: `tests/py/e2e/test_eval_e2e.py`

**Interfaces:**
- Produces: `bool exact::is_euler_e(std::span<const parser::Token> row)`; `Value exact::exp_of_root(Value degree, const Calculator &c, Calculator::AngleUnit unit)`; `OpId::Pow` latex rule (`pow_rule` calling `pow_of_log` then `pow_of_e`); `OpId::Root` latex rule (`root_of_e`); `OpId::Sqr`, `OpId::Cube`, `OpId::Recip`, `OpId::Sqrt`, `OpId::Cbrt` token rules (`exp_const_power<Num, Den>`); `unwrap_paren` in `log_of_base`, `same_row` (with `!a.empty()`) and `log_subscript`; `log_of_power` declines an empty exponent.

- [ ] **Step 1: Fetch exact 80-digit FLINT reference strings** for the BigReal and BigComplex rows in the spec using `scripts/probe ref "EXPR" --digits 80` on each row's python-flint form (`exp(710)`, `exp(acb(1000, 1))`, `exp(fmpq(3**40, 3**39))`, ...), then measure the bounds on Boost 1.90 from the exp form each row will run as after the fix, not the row itself, which still raises the double `e` before Step 5: `scripts/probe eval "exp(710)" --only eval --unit RAD | scripts/probe grade - --expected "exp(710)"` (`rel 1.01e-70`, where `e^{710}` gives `rel 6.15e-14` today), `exp(1000)/exp(999)` for `e^{1000}/e^{999}` (`e^{710}`, `e^{1000}`, `e^{-720}`, `e^{-1000}`, `e^{10^{6}}`, `e^{-10^{6}}`, `e^{1000+i}`, `e^{-709}`, `e^{-744}`, `e^{-745.5}`, `e^{-746}`, `e^{-747}`, `e^{10^{7}}`, `e^{710+i}`, `e^{-1000+i}`, `e^{1e-400i}`, `e^{9007199254740993i}`, `e^{3^{40}/3^{39}}`, `e^{1000}/e^{999}`).
- [ ] **Step 2: Write the failing native unit tests** in `src/native/tests/unit/test_eval.cpp`:
  - Extend `RulePresence` (`:129`) to `{bool token; bool value; bool latex = false;}` and assert `tcalc::eval::exact::latex_rule(tc.input) != nullptr == tc.expected.latex` in the `exact_rule_cases` loop (`:951`).
  - Add `exact_rule_cases` rows (`:943`) for `OpId::Exp` (`{true, false, false}`), `OpId::Pow` (`{false, false, true}`), `OpId::Log` (`{false, false, true}`), `OpId::Root` (`{false, false, true}`), `OpId::Sqr` (`{true, false, false}`), `OpId::Cube` (`{true, false, false}`), `OpId::Recip` (`{true, false, false}`), `OpId::Sqrt` (`{true, false, false}`), `OpId::Cbrt` (`{true, false, false}`).
  - Add a `std::vector<EvalCase>` table (`:75`, looped with `test_detail::with_case`) covering: `e²` (`7.38905609893065`), `(e)²` (`7.38905609893065`), `e³` (`20.085536923187668`), `((e))³` (`20.085536923187668`), `³√e` (`1.3956124250860895`), `cbrt(e)` (`1.3956124250860895`), `cbrt((e))` (`1.3956124250860895`), `(e)^{ln(5)}` (`std::int64_t{5}`), `(10)^{log(5)}` (`std::int64_t{5}`), `(e)^{log_{e}(5)}` (`std::int64_t{5}`), `(10)^{log_{10}(5)}` (`std::int64_t{5}`), `log_{(e)}(e^{5})` (`std::int64_t{5}`), `log_{e}((e)^{5})` (`std::int64_t{5}`), `log_{(2)}(2^{62})` (`std::int64_t{62}`), `(-e)^{2}` (`7.3890560989306495`).
  - Add two direct `LatexToken` unit checks (constructing `Token{TokenKind::Latex, tcalc::parser::LatexToken{tcalc::parser::LatexKind::Root, OpId::Root, ...}}` with `Co`, `N`, `Op_` from `test_tokens`): base `e` with degree `1/70` (`2.515438670919167e+30`) and base `e` with empty degree (`1.6487212707001282`, verifying empty-degree decline).
- [ ] **Step 3: Write the failing Python e2e tests** in `tests/py/e2e/test_eval_e2e.py`:
  - `ROOT_CASES` (`:1419`, `test_root_correctly_rounded`), red before fix: `e^{10}` (`22026.465794806718`, ulps 0), `e^{70}` (`2.515438670919167e+30`, ulps 0), `e^{100}` (`2.6881171418161356e+43`, ulps 0), `e^{700}` (`1.0142320547350045e+304`, ulps 0), `e^{709}` (`8.218407461554972e+307`, ulps 0), `e^{-70}` (`3.975449735908647e-31`, ulps 0), `e^{e}` (`15.154262241479264`, ulps 1), `e²` (`7.38905609893065`, ulps 0), `(e)²` (`7.38905609893065`, ulps 0), `e³` (`20.085536923187668`, ulps 0), `((e))³` (`20.085536923187668`, ulps 0), `³√e` (`1.3956124250860895`, ulps 0), `cbrt(e)` (`1.3956124250860895`, ulps 0), `cbrt((e))` (`1.3956124250860895`, ulps 0), `e^{709.5}` (`1.3549863193146328e+308`, ulps 0), `e^{-708}` (`3.307553003638408e-308`, ulps 0), `-e^{2}` (`-7.38905609893065`, ulps 0).
  - `ROOT_CASES`, green guards: `e⁻¹` (`0.36787944117144233`, ulps 0), `√e` (`1.6487212707001282`, ulps 0), `√(e)` (`1.6487212707001282`, ulps 0), `√((e))` (`1.6487212707001282`, ulps 0), `e^{1/2}` (`1.6487212707001282`, ulps 0), `e^{1/3}` (`1.3956124250860895`, ulps 0), `e^{0.1}` (`1.1051709180756477`, ulps 0), `e^{i}` (`complex(0.5403023058681398, 0.8414709848078965)`, ulps 0), `e^{0}` (`1.0`, ulps 0), `e^{1}` (`2.718281828459045`, ulps 0), `e^{}` (`1.0`, ulps 0), `e^{709+i}` (`complex(4.4404245020420765e+307, 6.915551420227227e+307)`, python-flint's double of each part, ulps 1), `(-e)^{2}` (`7.3890560989306495`, ulps 0).
  - BigReal overflow/underflow guards: `e^{10^{20}}` (`"BigReal"`, `"inf"`) beside `factorial-overflows-to-inf` (`:335`), and `e^{-10^{20}}` (`"0"`, `id="e-neg-huge"`) in `test_bigreal_exact_results` (`:1108`, asserting `Decimal(str(out)) == Decimal("0")`).
  - New parametrized test beside `test_bigreal_close_results` (`:1352`), `test_e_power_big_accuracy`, backed by a `@dataclass(frozen=True)` (`BigExpCase(expr, real, imag, rel, id)` where `imag: str | None = None`). Uses `localcontext(Context(prec=100, Emax=MAX_EMAX, Emin=MIN_EMIN))`, checks `abs(got - want) <= abs(want) * bound` (or `got == want` if `want == 0`), and splits `BigComplex` via `_split_bigcomplex_text(calc_native.decimal_text(out, 100))` scanning backwards with `range(len(s) - 1, 0, -1)` (never mistaking a leading unary `-` for the delimiter). The bounds below were calibrated on `2026-12-03` against `max(Boost 1.83, Boost 1.90)`; they are the upper limit, and each is replaced by the tightest bound the Boost 1.90 measurement of Step 1 passes, dated:
    - `"1e-55"`: `e^{-745.5}`
    - `"1e-59"`: `e^{10^{7}}`
    - `"1e-60"`: `e^{710}`, `e^{1000}`, `e^{-720}`, `e^{-1000}`, `e^{10^{6}}`, `e^{-10^{6}}`, `e^{-709}`, `e^{-744}`, `e^{-746}`, `e^{-747}`
    - `"1e-65"`: `e^{3^{40}/3^{39}}`, `e^{1000}/e^{999}`
    - `"1e-47"`: `e^{1000+i}`, `e^{710+i}`, `e^{-1000+i}`
    - `"1e-50"`: `e^{1e-400i}`, `e^{9007199254740993i}`
  - `test_collection_eval_errors` (`:922`): `param("e^{[1, 2]}", "unsupported operand type for exp", id="e-pow-list-names-exp")`.
  - `test_log_inverse_exactness_the_golden_table_cannot_pin` (`:2303`): add `param("(e)^{ln(5)}", int, 5, None, id="log-inverse-wrapped-e-exact")`, `param("(10)^{log(5)}", int, 5, None, id="log-inverse-wrapped-ten-exact")`, `param("(e)^{log_{e}(5)}", int, 5, None, id="log-inverse-wrapped-explicit-e-exact")`, `param("(10)^{log_{10}(5)}", int, 5, None, id="log-inverse-wrapped-explicit-ten-exact")`, `param("log_{(e)}(e^{5})", int, 5, None, id="log-of-power-wrapped-subscript-exact")`, `param("log_{e}((e)^{5})", int, 5, None, id="log-of-power-wrapped-base-exact")`, `param("log_{(2)}(2^{62})", int, 62, None, id="log-of-power-wrapped-two-exact")`; update the two pinned decline rows to `e^{2ln(3)}` -> `9.000000000000002` and `e^{ln(2)+ln(3)}` -> `6.0` with a dated (`2026-12-03`) comment naming the exponent's double (`findings/e-power.md`).
- [ ] **Step 4: Verify red.** Run `make native-build && make native-test`, then `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -k "root_correctly_rounded or e_power_big_accuracy or e-pow-list-names-exp or log_inverse_exactness or e-neg-huge" -q`. Expected: every new bug row fails and every new guard row passes.
- [ ] **Step 5: Implement** `exact.hpp` and `exact.cpp`:
  - `src/native/lib/eval/internal/exact.hpp`: declare `bool is_euler_e(std::span<const parser::Token> row);` and `Value exp_of_root(Value degree, const Calculator &c, Calculator::AngleUnit unit);`.
  - `src/native/lib/eval/exact.cpp`:
    - Include `"types.hpp"` directly for `kSquare` and `kCube`.
    - Move `args_of` from `eval.cpp`'s anonymous namespace into a new `src/native/lib/eval/internal/helpers.hpp`, and include it in `eval.cpp` and `exact.cpp`; no second helper is written.
    - Update `same_row(a, b)`: `a = unwrap_paren(a); b = unwrap_paren(b); return !a.empty() && a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());`.
    - Define `is_euler_e(row)`: `row = unwrap_paren(row); return row.size() == 1 && row[0].kind == TokenKind::Const && std::get<parser::ConstToken>(row[0].data).id == consts::ConstId::EulerNumber;`.
    - Update `log_of_base(row)`: call `row = unwrap_paren(row);` once at entry, return `OpId::Ln` when `is_euler_e(row)`, return `OpId::Log` when `row.size() == 1 && row[0].kind == TokenKind::Number && std::get<parser::NumberToken>(row[0].data).value == "10"`.
    - Define `exp_of_root(Value degree, c, unit)`: if `std::holds_alternative<Collection>(degree)`, return `apply(c, OpId::Exp, args_of(std::move(degree)), unit)`; otherwise compute `Value exponent = apply(c, OpId::Div, args_of(Value{std::int64_t{1}}, std::move(degree)), unit);`, so a zero degree of any arm is Div's `Math error` (`(0i)⁻¹` is `BigComplex inf`, which Recip would hand to exp), and return `apply(c, OpId::Exp, args_of(std::move(exponent)), unit);`.
    - Define `pow_of_e(base, exponent, c, unit)`: if `exponent.empty() || !is_euler_e(base)`, return `std::nullopt`; return `apply(c, OpId::Exp, args_of(eval_row(exponent, c, unit)), unit);`.
    - Define `pow_rule(base, exponent, c, unit)`: try `pow_of_log(base, exponent, c, unit)` first, then `pow_of_e(base, exponent, c, unit)`.
    - Define `root_of_e(base, degree, c, unit)`: if `degree.empty() || !is_euler_e(base)`, return `std::nullopt`; return `exp_of_root(eval_row(degree, c, unit), c, unit);`.
    - Define `template <int Num, int Den = 1> std::optional<Value> exp_const_power(OpId, std::span<const Token> arg, const Calculator &c, Calculator::AngleUnit unit)`: if `!is_euler_e(arg)`, return `std::nullopt`; return `apply(c, OpId::Exp, args_of(Value{Rational(Num, Den)}), unit);`.
    - Update `kExactRows`: wire `OpId::Pow` to `pow_rule`; add rows for `OpId::Root` (latex `root_of_e`), `OpId::Sqr` (token `exp_const_power<kSquare>`), `OpId::Cube` (token `exp_const_power<kCube>`), `OpId::Recip` (token `exp_const_power<ops::kReciprocal>`), `OpId::Sqrt` (token `exp_const_power<1, kSquare>`), `OpId::Cbrt` (token `exp_const_power<1, kCube>`).
- [ ] **Step 6: Verify green.** Run `make native-build && make native-test`, then `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q`. Expected: 0 failures across both suites.
- [ ] **Step 7: Commit (approval first).** Run `make cpp-format && make py-lint-fix`, then `make py-lint && make typecheck`; show the diff; on approval stage the four files by name (`fix/eval: route powers, roots and unary ops of e through exp`).

### Task 2: Flat binary `OpId::Root` on `e` in `walk_rpn`

**Files:**
- Modify: `src/native/lib/eval/eval.cpp` (`walk_rpn`, `:994`)
- Test: `src/native/tests/unit/test_eval.cpp`
- Test: `tests/py/e2e/test_eval_e2e.py`

**Interfaces:**
- Consumes: `exact::is_euler_e`, `exact::exp_of_root` (Task 1).
- Preserves: zero heap allocation on rows without `e`; existing `eval_op` error behavior on malformed `Root` with `< ops::kBinaryOperands` operands; exact stack semantics for all non-`e` and transformed-`e` bases.

- [ ] **Step 1: Fetch exact 80-digit FLINT reference string** for `(e)⌄(2^{70})` (and reuse `e^{1000}` for `(e)⌄(1/1000)`) via `scripts/probe ref "exp(fmpq(1, 2**70))" --digits 80`.
- [ ] **Step 2: Write the failing native unit tests** in `src/native/tests/unit/test_eval.cpp`:
  - Extend the `std::vector<EvalCase>` table from Task 1 with:
    - Red before fix: `(e)⌄(1/70)` (`2.515438670919167e+30`), `e⌄e⌄2` (`1.8340573791984875`).
    - Green guards: `e⌄e` (`1.444667861009766`), `e!⌄3` (`1.6211794079207502`, proving slot 0 was trimmed after `Fact` popped `e` and before pushing `e!`), `e + 2⌄3` (`3.978202878353918`), and `e²⌄3` (matching `apply(c, OpId::Root, {eval_text(c, "exp(2)"), Value{Rational(kCube)}}, kRad)`, proving unary token lookahead never tags slot 0).
  - Add a `MsgCase` (`:105`) row for `(e)⌄([1, 2])` expecting `"unsupported operand type for exp"`.
- [ ] **Step 3: Write the failing Python e2e tests** in `tests/py/e2e/test_eval_e2e.py`:
  - `ROOT_CASES`, red before fix: `(e)⌄(1/70)` (`2.515438670919167e+30`, ulps 0), `e⌄e⌄2` (`1.8340573791984875`, ulps 0).
  - `ROOT_CASES`, green guards: `(e)⌄(3)` (`1.3956124250860895`, ulps 0), `(e)⌄(-2)` (`0.6065306597126334`, ulps 0), `e⌄-2` (`0.6065306597126334`, ulps 0), `e⌄e` (`1.444667861009766`, ulps 0), `(e)⌄(10^{6})` (`1.0000010000005`, ulps 0), `(e)⌄(i)` (`complex(0.5403023058681398, -0.8414709848078965)`, ulps 0).
  - `test_e_power_big_accuracy`, red before fix: `(e)⌄(1/1000)` (same 80-digit FLINT value as `e^{1000}`, bound `"1e-60"`), `(e)⌄(2^{70})` (80-digit FLINT value from Step 1, bound `"1e-65"`), and the guard `f"(e)⌄({I64_MIN})"` (python-flint `exp(fmpq(-1, 2**63))` at 80 digits, a BigReal through Div's exact reciprocal; bound measured on Boost 1.90 like Task 1 Step 1).
  - `test_collection_eval_errors`: `param("(e)⌄([1, 2])", "unsupported operand type for exp", id="e-root-list-names-exp")` `param("(e)⌄(0)", "Math error", id="e-root-zero-degree-math-error")` and `param("(e)⌄(0i)", "Math error", id="e-root-complex-zero-degree-math-error")`.
- [ ] **Step 4: Verify red.** Run `make native-build && make native-test`, then `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -k "root_correctly_rounded or e_power_big_accuracy or e-root-" -q`. Expected: `(e)⌄(1/70)`, `e⌄e⌄2`, `(e)⌄(1/1000)`, `(e)⌄(2^{70})`, `(e)⌄([1, 2])` fail; all guard rows pass.
- [ ] **Step 5: Implement** `euler_slots` in `walk_rpn` (`src/native/lib/eval/eval.cpp:994`):
  - Declare `std::vector<std::size_t> euler_slots;` beside `stack` (unreserved, zero allocation when a row has no `e`).
  - Update the stale comment at `eval.cpp:1009` (`// consume the op too`).
  - In `TokenKind::Const`: if `exact::is_euler_e(rpn.subspan(i, 1))`, call `euler_slots.push_back(stack.size());` before `stack.push_back(...)`.
  - In `TokenKind::Paren`: after `if (!paren.has_open) break;`, evaluate `Value v = eval_elements(paren.elements, paren.kind, c, unit);`, then if `exact::is_euler_e(rpn.subspan(i, 1))` call `euler_slots.push_back(stack.size());`, then `stack.push_back(std::move(v));`.
  - In `TokenKind::Op`:
    - Read `const OpId op_id = std::get<parser::OpToken>(tok.data).op_id;`.
    - When `op_id == OpId::Root && stack.size() >= ops::kBinaryOperands`:
      - Compute `const std::size_t base_slot = stack.size() - ops::kBinaryOperands;`.
      - Pop entries from `euler_slots` while `!euler_slots.empty() && euler_slots.back() >= base_slot`, setting `base_is_e = true` when `euler_slots.back() == base_slot`.
      - If `base_is_e`: `Value degree = pop_operand(stack); stack.pop_back(); stack.push_back(exact::exp_of_root(std::move(degree), c, unit)); break;`.
    - Otherwise: `Value result = eval_op(op_id, stack, c, unit); while (!euler_slots.empty() && euler_slots.back() >= stack.size()) euler_slots.pop_back(); stack.push_back(std::move(result));`.
- [ ] **Step 6: Verify green.** Run `make native-build && make native-test`, then `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q`. Expected: 0 failures across both suites.
- [ ] **Step 7: Commit (approval first).** Run `make cpp-format && make py-lint-fix`, then `make py-lint && make typecheck`; show the diff; on approval stage the three files by name (`fix/eval: route flat binary root of e through exp`).

### Task 3: User manual, cost measurements and superpowers docs

**Files:**
- Modify: `docs/user-manual.md` (`### Scientific notation and the constant e`, `:162`)
- Modify: `docs/superpowers/findings/e-power.md`
- Commit alongside: `docs/superpowers/findings/README.md`, `docs/superpowers/specs/2026-12-02-e-power-exp-design.md`, `docs/superpowers/plans/2026-12-03-e-power-exp.md`

- [ ] **Step 1: Measure post-fix timings.** Run `scripts/native_probe eval FORM --unit RAD --time 20001` (same iteration count as Baseline) on the same 6 `e` rows (`e^{70}`, `e^{1000}`, `e²`, `³√e`, `(e)⌄(3)`, `√(e)`) and 5 non-`e` rows (`2^{70}`, `2²`, `³√2`, `√2`, `(2)⌄(3)`). Record the before/after table in `docs/superpowers/findings/e-power.md` with date and commit hash, and include the numbers in the report for the human agent.
- [ ] **Step 2: Update `docs/user-manual.md`** under `### Scientific notation and the constant e` (`:162`): add one or two sentences matching the manual's bold and math style (no backticks, as in `**10e**` and `**[1,2]+1**`), stating that a power or a root of *e* is computed as **exp** of its exponent, so an error in one names **exp** (for example, $e^{[1,2]}$ and **(e)⌄([1,2])**).
- [ ] **Step 3: Verify doc hygiene and full checks.** Confirm zero em dashes, zero horizontal rules and zero hard-wrapped paragraphs across all modified Markdown files; verify `make py-lint` and `make typecheck` stay green.
- [ ] **Step 4: Commit (approval first).** Show `git diff --stat` and the diff; on approval stage the five doc files by name (`docs: document e power through exp, spec, plan and timings`).
