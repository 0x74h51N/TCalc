# mod and trig past BigReal's digits Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** mod, sin, cos, tan and `∠` answer an integer at or past $10^{72}$ written as a power, a factorial or a literal BigReal holds whole exactly (mod) or within 1 ulp (trig), a BigReal below $10^{72}$ within 1 ulp in every unit, `needs multiprecision mode` for a BigReal computed at or past $10^{72}$, and master's answer everywhere else.

**Architecture:** the exact layer (`eval/exact.cpp`) answers what the tokens prove past the line: a `from_call` rule for mod and the token rules of sin, cos, tan and `∠` read a power or factorial with gcd's reader (now signed) and a long literal from its held value; below the line they hand the value to the path master takes. The eval layer draws the line: `apply` refuses a BigReal first operand, as it arrived, at or past $10^{72}$ for the ops whose row carries `Trait::ReadsLowDigits`. The kernels keep no line: DEG and GRAD reduce modulo a turn, and RAD past $1/\varepsilon$ reduces modulo $\pi/2$ in a `cpp_bin_float` sized to the argument.

**Tech Stack:** C++20, Boost.Multiprecision 1.90 (`cpp_int`, `cpp_dec_float`, `cpp_bin_float`), pybind11, pytest.

**Spec:** `docs/superpowers/specs/2026-12-10-mod-trig-past-bigreal-design.md`; measurements in `docs/superpowers/findings/mod-trig-past-bigreal.md`.

## Global Constraints

- The line is $10^{72}$, one constant (`calc_detail::kExactBigDigits = 72`, Task 1) and one test of a BigReal against it (`calc_detail::past_exact_digits`, Task 3).
- The error is the existing `tcalc::errmsg::kNeedsMultiprecision`; no new error kind or message.
- No line in a kernel. Below the line, master's path and master's arms: the exact layer answers only past it.
- gcd and lcm keep master's results and speed: the reader gains only the sign.
- A literal's text is never parsed for its exponent (#333): a long literal is read from the BigReal `literal_value` holds, its significant digits from `tcalc::detail::significant_digits` (`value.hpp:267`).
- An ordinary call pays nothing new: an operand that is no power, factorial or long literal is told apart by its token shape alone.
- Within 1 ulp is the trig target; the native wide-reduction rows are held to the BigReal table's `big_rel_tol` of `1e-48`.
- No magic numbers: every width and line is a named `constexpr` with a one-line why.
- Native rows through `test_detail::with_case`; calls of a different signature in tables of their own.
- Commits split as far as they go (code, native tests, Python e2e tests apart), each after the human agent's approval of its diff; no commit leaves a test it adds red; the docs (spec, plan, findings) are committed last; `make cpp-format` and `make py-lint-fix` before each commit; no clang-tidy run.
- Tests and findings are written without LaTeX operation forms; only `Pow` in e2e strings is `a^{b}`. A BigReal past 16 digits is checked with `calc_native.decimal_text` or a difference against 0.

## As built (2026-12-10)

- Task 1: b133690, bf1bb0c, 93397f7.
- Task 2: 4346160, 1c68641, 7f6c782, 6d95500, b204b23, 25708d5. Written on existing code after the human agent's review: `trunc_div`'s exact branch became `trunc_div_exact`, a template over the rational type; `cpp_rat_to_big` left `closed_forms.cpp`'s anonymous namespace; results through it and `value_from_big_rational`, the divisor through `to_rational`. `NotInteger` stays master's and the rule declines on it. `held_literal` returns `std::optional<BigInt>` with no line of its own. `past_exact_digits` (both overloads) came in here, not in Task 3. The divisor is evaluated, not read from its tokens, except a literal; a divisor that is not exact is `kNeedsMultiprecision` at once.
- Task 3: 8a2281b, 99aa416, a61656f. The trait went on all five rows here (not mod alone), so the trig rows past $10^{72}$ already answer nmm.
- Task 4: fbae8ae (`from_quadrant` and `wide_sin_cos` together: the separate refactor commit failed in the pre-commit format on a partly staged file), 365789b. Three widths (512, 4096, `kMaxIntBits + 256`), measured, not five.
- Task 5: 14f579c, 72b5197, f36db18, e782761 (the e2e rows; its message amended). `at_tan_pole` is the double arm's test made a template.
- Whole-branch review (2026-12-10, findings), 045eccc to 5487e36: four regressions against master fixed, each with its e2e row red first (a held divisor's remainder rounded through `item_of`, a divisor off the reals declines, a whole double divisor below $2^{53}$, the line thrown after `coerce`). Simplified on existing code: `trunc_div_exact` and `rational_parts(WideRational)` gone (the remainder is `CppRat(n·q mod p, q)`, as `huge_mod`), `past_exact_digits` one template, the quadrant by `fmod`, `odd_integer` and `powm`'s `uint64` exponent reused; the native `∠` cases one table, a duplicate width row and restating e2e rows dropped.
- Second review (2026-12-10, findings), cd1dac7 to 1a20238: the BigReal mod kernel throws `kNeedsMultiprecision` on a remainder still not below its divisor; `promote_range` keeps the double of a trait op whose first operand is a double of at least 1; `significant_digits` left as master's; `held_literal` reads the argument's value, evaluated once with `eval_element`.
- Task 6: f712e9c, ec8ba94, 520fa04, d658e12. `angle_of` looks at a power, a factorial or a long literal only, evaluates it once and reads its tokens only for a BigReal past $10^{72}$; `trig_from_tokens` keeps its walk and ends in it; `∠`'s row takes it. Shared on existing code: `calc_detail::trig_of` (out of `real_half_turns`), `calc_detail::big_complex` and `calc_detail::turn_of` (out of `trig.cpp`), `exact_rest` (mod's remainder), `plain_operand` (mod's first exit); `eval_element` takes a token span and is declared in `eval/internal/helpers.hpp`, out of `pub/`. The test is `test_trig_big_argument`, 36 rows, two golden rows for a stray close paren, and two RAD rows in `test_raises_needs_multiprecision`. A first version that read every power from its tokens was dropped for its cost (findings).
- Whole-branch review after Task 6 (2026-12-11, findings): f38f942, 2faddf5, 0172f80, a4ad6ac, 5cf3a1d, 4552a80. The BigReal trig kernels leave a BigReal past $10^{72}$ and inf to Boost; `apply` reads the line before `coerce`; gcd folds the signed integer; `held_literal` takes gcd's bit bound and the text its caller found; `exact_divisor` reads `const_coeff`.

## Review Focus

- A power whose exponent is a bound variable in an iterated body (`\sum_{n=1}^{3} mod(10^{n+80},7)` is 15). Pinned in Task 2.
- An empty or list divisor beside any dividend (`mod(2^{3},)`, `mod(2^{3},[1,2])`, `mod(2.5^{3},[1,2])`): today's Invalid errors. Pinned in Task 2.
- A double or a small power through mod keeps master's arm (`mod(2^{5},1e1)` the float `2.0`, `mod(1e100,1e400)` the BigReal `1e+100`). Pinned in Tasks 2 and 3.
- A zero sine of a double that is an exact multiple of a half turn in DEG (`sin(360*2e0^{250})`). Pinned in Task 5.
- A negative angle past the line (`sin((-10)^{401})`, `sin(-(10^{400}))`): the quadrant from the magnitude, the sign by parity. Pinned in Tasks 4 and 6.

### Task 1: The line constant, and `item_of` learns the sign (done)

Commits b133690, bf1bb0c, 93397f7.

### Task 2: The reader keeps the sign; mod reads an integer past the line exactly (#291), done: see As built for what differs from the text below

**Files:**
- Modify: `src/native/lib/eval/exact.cpp` (`IntRow`, `int_row`, `HugePower`, `NotInteger`, `power_arg`, `read_int_row`, `fold_rule`, a long-literal reader, `mod_rule`, a `kExactRows` row)
- Modify: `src/native/lib/calc/number_theory.cpp:32`, `src/native/lib/calc/internal/helpers.hpp` (`whole_of` into `calc_detail`)
- Test: `tests/py/e2e/test_eval_e2e.py` (golden table near `:724`, `test_bigreal_exact_results`, `TestRational.test_raises_math_error`, `test_collection_eval_errors`)

**Interfaces:**
- Produces: `boost::multiprecision::cpp_int calc_detail::whole_of(const BigReal &x);` declared in `calc/internal/helpers.hpp`, unchanged in behavior (x finite and whole).
- Produces: `IntRow { IntForm form; std::span<const Token> row; bool negative; }` (`int_row` sets `negative` for a leading `Negate`); `HugePower { std::uint64_t base; std::uint64_t exponent; bool negative; }`; `NotInteger { OpId op; std::vector<Value> operands; }` (Pow with base and exponent, Fact with n, as evaluated); `power_arg` signs a `BigInt` or `HugePower` by a negative base at an odd exponent, built as today; `read_int_row` applies the row's own minus to whichever arm it read (a `Value` through `apply(c, OpId::Negate, ...)`). `fold_rule` folds `abs` of each `BigInt` and still throws `integers_only` on a `NotInteger`.
- Produces: `std::optional<Arg> long_literal(std::span<const Token> row, const Calculator &c, Calculator::AngleUnit unit);`: `nullopt` unless the row without parens and a leading minus is one Number token whose text has more than `kExactBigDigits` characters or an `e`/`E`; then the `BigInt` of the value `literal_value` gives when it is a finite, whole BigReal at or past $10^{72}$ with at most `kMaxIntBits` bits and `significant_digits(text) <= kExactBigDigits` (via `whole_of`), else that `Value`; signed by the row's minus either way.
- Produces: `std::optional<Value> mod_rule(OpId id, std::span<const parser::ParenElement> args, const Calculator &c, Calculator::AngleUnit unit);` and `ExactRow{OpId::Mod, nullptr, nullptr, nullptr, mod_rule}`.
- Behavior of `mod_rule`, in order:
  - Two arguments, both non-empty; the dividend has a `long_literal` or an `int_row` shape; else decline before evaluating anything.
  - The dividend read once: a `BigInt` below $10^{72}$ becomes `to_value(item_of(a))`; a `NotInteger` becomes `apply(c, op, operands)`. The divisor is evaluated (`eval_row`), or read with `long_literal` or `read_int_row` when it has the shape. A Collection divisor declines.
  - A `Value` dividend (below the line, or any power that is no integer power): `apply(c, OpId::Mod, {dividend, divisor})`, master's path.
  - A `BigInt` at or past the line, or a `HugePower`: a zero divisor is `calc_detail::require_nonzero`'s Math error; an integer divisor b (Int64, a Rational with denominator 1, a whole BigReal below the line, a whole double below $2^{53}$, a `BigInt`) gives `a mod b`, or `powm(m, e, |b|)` signed for a `HugePower`; a Rational `p/q` gives `(a·q mod p)/q`, or `(powm(m, e, |p|)·(q mod |p|)) mod |p|` over q. The remainder's sign is the dividend's. The result is a BigReal (`to_big` of an Int64 `item_of`, a BigReal `item_of`, or the quotient through `checked_div`). Any other divisor: a `BigInt` goes to `apply` as `to_value(item_of(a))` (Task 3's line answers it), a `HugePower` throws `kNeedsMultiprecision`.

- [ ] **Step 1: Write the failing tests.** `test_bigreal_exact_results` rows: `mod(10^{81},7)` `"6"`, `mod(10^{81},-7)` `"6"`, `mod(2^{300},999999937)` `"868378523"`, `mod(-(2^{300}),999999937)` `"-868378523"`, `mod((-2)^{301},999999937)` `"-736757109"`, `mod(8^{4000/3},3)` `"1"`, `mod(10^{1000000},7)` `"4"`, `mod(2^{1000000},2.5)` `"1"`, `mod(100!,101)` `"100"`, `mod(60!,61)` `"60"`, `mod(2^{300},1/3)` `"0"`, `mod(2^{300},2.5)` `"1"`, `mod(10^{72},7)` `"1"`, `\sum_{n=1}^{3} mod(10^{n+80},7)` `"15"`, `mod(1e400,7)` `"4"`, `mod(2^{300},3^{100})-246601654656616169594743387163586554207851467166` `"0"`, `mod(-(2^{300}),3^{100})+246601654656616169594743387163586554207851467166` `"0"`; behavior nets, green today: `mod(2^{70},7)` `"2"`, `mod(1e-400,7)` `"1e-400"`. Golden (behavior net): `param("mod(2^{5},1e1)", "float", 2.0, id="mod-small-power-by-double")`. `test_raises_math_error`: `mod(2^{300},0)`. `test_collection_eval_errors` (behavior nets): `mod(2^{3},[1,2])` and `mod(2.5^{3},[1,2])` `"not defined for a list or point"`, `mod(2^{3},)` `"empty element"`.
- [ ] **Step 2: Run them.** `make native-build && PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -k "mod or gcd or lcm" -q`. Expected: the new exact rows FAIL with master's wrong numbers; the nets, the error rows, gcd and lcm pass. The nmm rows already in the tree are Task 3's and are not committed here.
- [ ] **Step 3: Implement `whole_of`'s move, the reader's sign and `NotInteger`'s operands, `long_literal`, `mod_rule` and its row.**
- [ ] **Step 4: Run the same command, then `make native-test` and `test_reductions_e2e.py -k "gcd or lcm"`.** Expected: all but Task 3's nmm rows pass. Time `gcd(2^{5},12)`, `gcd(2^{70},12)`, `gcd(25!,12)` against the spec's master numbers; a row past noise is reported.
- [ ] **Step 5: Stop for approval, then commit, split:** `whole_of` (`refactor/calc`), the reader (`refactor/eval`), the e2e rows (`test/eval`), `long_literal` and `mod_rule` (`fix/eval: mod reads a power, factorial or long literal past 10^72 exactly`).

### Task 3: `apply` draws the line (#291, #260), done

**Files:**
- Modify: `src/native/lib/calc/internal/helpers.hpp`, `src/native/lib/calc/number_theory.cpp:149` (`past_exact_digits`, used by `whole_operand`), `src/native/lib/parser/pub/ops.hpp:944` (`Trait`) and the rows of mod, sin, cos, tan and `∠`, `src/native/lib/eval/eval.cpp:411` (`apply`)
- Test: `src/native/tests/unit/test_eval.cpp` (beside the `apply` rows near `:526`), `tests/py/e2e/test_eval_e2e.py` (`test_raises_needs_multiprecision`, `test_bigreal_exact_results`, `test_bigreal_close_results`)

**Interfaces:**
- Produces: `bool calc_detail::past_exact_digits(const BigReal &x);`: `abs(x)` at or past $10^{72}$ (an infinity too); `whole_operand` uses it in place of its own `kRoundedFrom`.
- Produces: `Trait::ReadsLowDigits` (the op reads its first operand's lowest digits, a remainder or a turn, which a BigReal past $10^{72}$ may have lost) on the rows of mod, sin, cos, tan and `∠`.
- Behavior: in `apply`, before `coerce`, when the op has the trait and `args[0]` is a BigReal for which `past_exact_digits` holds, throw `kNeedsMultiprecision`.

- [ ] **Step 1: Write the failing tests.** Native, `with_case`: `"apply :: mod of a BigReal past exact digits"`, `EXPECT_THROWS(ctx, apply(c, OpId::Mod, {Value{BigReal("1e72")}, Value{std::int64_t{7}}}, Calculator::AngleUnit::RAD))`; `"apply :: sin of a BigReal past exact digits"`, the same with `OpId::Sin` and `{Value{BigReal("1e72")}}`; `"apply :: mod of a double past exact digits"` (net), `{Value{1e100}, Value{BigReal("1e400")}}` gives a BigReal. The e2e rows in the tree: `test_raises_needs_multiprecision` `mod-sum-past-bigreal-digits`, `mod-sum-past-bigreal-digits-wide-divisor`, `mod-negative-sum-past-bigreal-digits`, `mod-fraction-past-bigreal-digits`, `mod-at-the-line-plus-one`, plus `mod-literal-past-held-digits` (the 86-digit literal by 7), `sin(10^{100}+1)`, `sin(3·10^{80})`, `∠(3·10^{80})`; the nets in `test_bigreal_exact_results` and `test_bigreal_close_results`, plus `("mod(1e100,1e400)", "1e100")`.
- [ ] **Step 2: Run them.** `make native-build && make native-test` and `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -k "mod or intdiv or sin or cos or polar" -q`. Expected: the two native throws and the nine nmm rows FAIL; the nets, `mod(9e400,3e400)` and `mod(1e400,1e399)` pass.
- [ ] **Step 3: Implement `past_exact_digits`, the trait rows and the check.**
- [ ] **Step 4: Run the same commands, then the whole `test_eval_e2e.py`.** Expected: all pass.
- [ ] **Step 5: Stop for approval, then commit, split:** `past_exact_digits` (`refactor/calc`), native tests (`test/eval`), e2e rows (`test/eval`), the trait and check (`fix/eval: mod and trig of a BigReal computed past 10^72 need multiprecision mode`).

### Task 4: sin and cos of a wide argument, from one reduction (#260), done

**Files:**
- Modify: `src/native/lib/calc/internal/helpers.hpp` (declarations; the quadrant table of `fold_half_turns`, `:277`, shared), `src/native/lib/calc/trig.cpp` (definitions)
- Test: `src/native/tests/unit/test_trig.cpp` (two tables beside `big_unit_cases`, `:268`)

**Interfaces:**
- Produces: `template <class T> HalfTurns<T> from_quadrant(std::int64_t quadrant, const T &s, const T &k);` taken out of `fold_half_turns`, which then calls it; `fold_half_turns`'s results unchanged.
- Produces: `HalfTurns<BigReal> calc_detail::wide_sin_cos(const boost::multiprecision::cpp_int &n);` and `HalfTurns<BigReal> calc_detail::wide_sin_cos(const BigReal &x);` (radians).
- Behavior: the magnitude becomes a `cpp_bin_float` of a width at least its bits plus `kTrigFractionBits = 256` (50 digits of the result and guard), from the ladder 512, 1024, 2048, 4096 and `kMaxIntBits + 512` bits; `k = trunc(|x| / half_pi)`, `r = |x| - k·half_pi` (`boost::math::constants::half_pi` of the wide type), the quadrant `k mod 4`, and `from_quadrant` with `sin r`, `cos r` in BigReal; a negative argument flips `sin`. The `BigReal` overload takes 512 bits.

- [ ] **Step 1: Write the failing tests.** `cpp_int` rows `{.id, .input, .sin, .cos}` with `big_close` (`1e-48`), python-flint:
  - `"wide :: 10^75"` sin `0.98915122516842896728603477898107725702195701083192`, cos `0.14690082963617304342776407256130049604717259289688`
  - `"wide :: -10^75"` sin `-0.98915122516842896728603477898107725702195701083192`, cos as above
  - `"wide :: 10^200"` sin `0.96917148107026295906613534948015047781479833481459`
  - `"wide :: 10^400"` sin `-0.99853823198309772291615928069189819569651330348634`
  - `"wide :: 10^1000"` sin `0.65335979821036985694809946803976857426591654081541`
  - `"wide :: 10^4900"` sin `-0.60217379350574447641480121407209634915029920367512`
  - A BigReal row of its own: `"wide :: held 10^60/7"`, `BigReal("142857142857142857142857142857142857142857142857142857142857.1428571428571428")`, sin `0.93434778309374409596004202601444174395337467295334`.
- [ ] **Step 2: Run it.** `make native-build && make native-test`. Expected: does not compile (`wide_sin_cos` undeclared).
- [ ] **Step 3: Implement `from_quadrant` and both overloads.**
- [ ] **Step 4: Run it.** Expected: pass, the existing `fold_half_turns` rows too. Time each width at $10^{75}$, $10^{200}$, $10^{400}$, $10^{1000}$, $10^{4900}$ and record it in the findings file.
- [ ] **Step 5: Stop for approval, then commit, split:** `from_quadrant` (`refactor/calc`), native tests (`test/calc`), `wide_sin_cos` (`feat/calc`).

### Task 5: The BigReal trig kernels, `∠`, and a zero sine that stands (#260), done

**Files:**
- Modify: `src/native/lib/calc/trig.cpp:265-314` (`Calculator::sin`, `cos`, `tan`, `polar` of `const BigReal &`), `src/native/lib/eval/eval.cpp:150-214` (`escaped_double_range`, `widen_escaped`)
- Test: `src/native/tests/unit/test_trig.cpp` (`big_unit_cases`, `:268`; `polar` rows; one throw), `tests/py/e2e/test_eval_e2e.py` (`test_tan_pole_raises`, `:3028`; `test_trig_declines_stay_float`, `:2995`)

**Interfaces:**
- Consumes: `wide_sin_cos(const BigReal &)` (Task 4), `calc_detail::trunc_div`, `turn_of` (`trig.cpp:58`), `Trait::ReadsLowDigits` (Task 3).
- Behavior, one shared step for the four, no line: DEG and GRAD, an argument of at least a turn becomes `trunc_div(a, BigReal(turn_of(unit))).rem` before `to_radians`; tan at an odd quarter turn of the reduced argument is `calc_detail::math_error()`, as the double `tan` checks it (`trig.cpp:281`). RAD: from `kBoostTrigLine = 1 / std::numeric_limits<BigReal>::epsilon()` (`1e49`, measured) `wide_sin_cos`; below, Boost as today. `polar` builds its BigComplex from one step's cosine and sine.
- Behavior: for an op with `Trait::ReadsLowDigits`, a double result of zero from a double first operand of magnitude at least 1 is no escape (`escaped_double_range` takes it as `exact_zero`), so `promote_range` keeps it.

- [ ] **Step 1: Write the failing tests.** `big_unit_cases` rows:
  - `"sin :: 16e48"` RAD `0.94469284609871794186112331663496334366321338589823`
  - `"sin :: 1e60"` RAD `0.83038976521934266466406178542132875664117585146307`
  - `"cos :: 1e60"` RAD `-0.55718294824856670897291642059139899268913289606719`
  - `"tan :: 1e60"` RAD `-1.4903359261613561946874765171973307646050131619834`
  - `"sin :: 1e71"` RAD `-0.99644574104414898731497705902023989943382425196741`
  - `"sin :: 1e60 in degrees"` DEG `-0.98480775301220805936674302458952301367064325171984`
  - `"sin :: 1e60+100 in grads"` GRAD `1`
  - `polar` rows of their own (parts with `big_close`): `"polar :: 1e60"` RAD cos `-0.55718294824856670897291642059139899268913289606719`, sin `0.83038976521934266466406178542132875664117585146307`; `"polar :: 1e60 in degrees"` DEG cos `0.17364817766693034885171662676931479600037567718407`, sin `-0.98480775301220805936674302458952301367064325171984`.
  - A single case with a one-line reason: `EXPECT_THROWS(ctx, c.tan(BigReal("100000000000000000170"), U::DEG))`.
  - `test_tan_pole_raises`: `param("tan(10^{20}+170)", calc_native.AngleUnit.DEG, id="tan-pole-deg-bigreal")`. `test_trig_declines_stay_float`: `param("sin(360*2e0^{250})", calc_native.AngleUnit.DEG, 0.0, id="sin-deg-double-whole-turns-past-boost-line")` (a net) and `param("sin(360*2e0^{100})", calc_native.AngleUnit.DEG, 0.0, id="sin-deg-double-whole-turns")` (`0.342...` BigReal on master).
- [ ] **Step 2: Run them.** `make native-build && make native-test`, `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -k "tan_pole or declines" -q`. Expected: the seven rows, the two `polar` rows, the throw, the pole row and `sin-deg-double-whole-turns` FAIL; the 2^{250} net passes.
- [ ] **Step 3: Implement the kernel step and the zero rule.**
- [ ] **Step 4: Run them, then the whole `test_eval_e2e.py`.** Expected: all pass, the existing rows too.
- [ ] **Step 5: Stop for approval, then commit, split:** native tests (`test/calc`), e2e rows (`test/eval`), the kernels (`fix/calc: BigReal trig and polar reduce past Boost's line and modulo a turn`), the zero rule (`fix/eval: a zero sine of a whole number of half turns is no underflow`).

### Task 6: sin, cos, tan and `∠` read an integer past the line (#260), done: see As built for what differs from the text below

**Files:**
- Modify: `src/native/lib/eval/exact.cpp:62-82` (`trig_from_tokens`), `polar_from_tokens` and its `kExactRows` row
- Test: `tests/py/e2e/test_eval_e2e.py` (a new test beside `test_trig_declines_stay_float`, `:2995`)

**Interfaces:**
- Consumes: `int_row`, `read_int_row`, `held_literal`, `Arg` (Task 2), `wide_sin_cos(const cpp_int &)` (Task 4), `value_from_big_rational`, `at_half_turns`, `Calculator::half_turns`, `trig_from_value`.
- Behavior, after `trig_fn_of`, in every unit; RAD first runs its π-multiple walk, unchanged:
  - An argument `held_literal` or `int_row` reads is read once. A `BigInt` below $10^{72}$ (through `value_from_big_rational`) and a `Value` go on as their value: `trig_from_value` when it answers, else `apply(c, id, {v}, unit)`, the path master takes. A `NotInteger` declines and the call evaluates it (Task 7 times the loop).
  - A `BigInt` N at or past $10^{72}$: RAD gives `wide_sin_cos(N)` (tan is sin over cos); DEG and GRAD give N modulo 360 or 400 in `cpp_int`, signed, as a Rational to `c.half_turns` then `at_half_turns`. A `HugePower`: RAD throws `kNeedsMultiprecision`; DEG and GRAD reduce it with `powm`.
  - Any other argument: RAD declines after its walk, DEG and GRAD at once, as today.
  - `∠`: `polar_from_tokens`, `ExactRow{OpId::Polar, polar_from_tokens, nullptr, nullptr, nullptr}`, the same reading: past the line, RAD gives the BigComplex of one `wide_sin_cos(N)`, DEG and GRAD `apply(c, OpId::Polar, {BigReal(N mod turn)}, unit)`; below it, `apply` on the value.

- [ ] **Step 1: Write the failing test.** `@dataclass(frozen=True) class TrigBigCase: expr: str; unit: calc_native.AngleUnit; exact: str | None; id: str`, one table, and `test_trig_big_argument(case)`: `exact is None` expects `Error` matching `needs multiprecision mode`; else the result (`float`, `Rational`, a `BigReal` read with `calc_native.decimal_text(out, 100)`, a `BigComplex` split with `_split_bigcomplex_text`, or a `complex`, each part against its own) is within `math.ulp(float(part))` of `Decimal(part)`; a complex `exact` is written `re+imi`. Its own function because the golden table compares at `pytest.approx` and runs in RAD only. Rows: every row of the spec's trig table but the pole and the two double-zero rows, plus `sin 10^{75}` RAD `0.989151225168429`, `sin(10^{10^{7}})` RAD `None`, `sin(10^{10^{7}})` DEG `-0.984807753012208`.
- [ ] **Step 2: Run it.** `make native-build && PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -k "trig" -q`. Expected: the power, factorial and literal rows past $10^{72}$ FAIL with `needs multiprecision mode`; the rest pass.
- [ ] **Step 3: Implement the rules.**
- [ ] **Step 4: Run it, then the whole e2e file.** `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q`. Expected: all pass.
- [ ] **Step 5: Stop for approval, then commit, split:** the e2e test (`test/eval`), the trig rule (`fix/eval`), the `∠` rule (`fix/eval`).

### Task 7: Performance gate, findings and the issue texts, done: findings (Performance gate), #291, #260 and #275 edited 2026-12-11

**Files:**
- Modify: `docs/superpowers/findings/mod-trig-past-bigreal.md`

- [ ] **Step 1: Build master beside the branch.** A detached worktree of 2dcc808 in the session's scratch directory, `make native-build` there.
- [ ] **Step 2: Time both.** In each tree, from stdin (zsh does not split a variable): `scripts/native_probe eval --unit RAD --time 2000 -` with `sin(2)`, `sin(2.5)`, `sin(2^{5})`, `sin(10^{75})`, `sin(10^{100}+1)`, `mod(30,7)`, `mod(2^{300},7)`, `gcd(2^{5},12)`, `gcd(2^{70},12)`, `gcd(25!,12)`; the same with `--unit DEG` for the sin rows; and `--time 20` for `\sum_{n=1}^{1000} sin(n^{2})`, `\sum_{n=1}^{1000} sin(n^{1/2})`, `\sum_{n=1}^{1000} mod(n!,7)` in RAD and DEG. Gate: every row below the line within noise of master; a row past it is reported with its cost.
- [ ] **Step 3: `make py-benchmark`.** Expected: no row slower than master's run beyond its noise.
- [ ] **Step 4: Record** the timings, the date and both commits in the findings file.
- [ ] **Step 5: Draft the GitHub texts and show them to the human agent, before and after, without posting:** #291's title (intdiv out), its Expected section and Cases; #260's plan checkboxes and Cases; #275's mode-off list (the rows a computed BigReal past $10^{72}$ leaves nmm).
- [ ] **Step 6: Stop for approval, then commit the docs last.** `docs/specs: mod and trig past BigReal's digits, the spec, plan and findings`.
