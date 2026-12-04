# Exact BigReal results and held digits under Boost 1.85+ guard limbs

Issue #303. Status: Approved (Approach A, Option 2a, Option 3a, Decision 4; Boost 1.83 vs 1.90 differential verified via `scripts/probe eval ... --vs`). Prior findings: [boost-190-guard-limb.md](../findings/boost-190-guard-limb.md). Related: #288 ([2026-11-28-integer-under-guard-digits-design.md](2026-11-28-integer-under-guard-digits-design.md)).

## The bug

Boost 1.85 (`boostorg/multiprecision` commit `19910ae9`, PR 585) changed `cpp_dec_float` multiplication to keep the last limb that Boost 1.83 dropped. Because `cpp_dec_float` divides as `a * (1/b)` without rounding, that kept limb exposes guard-digit noise on exact quotients and on `cpp_bin_float_50` to `cpp_dec_float` conversions. Four tests green on CI (Boost 1.83) failed on Boost 1.90 and are temporarily suppressed (`TODO(#303)` in `src/native/tests/unit/test_eval.cpp:777`, `xfail` in `tests/py/e2e/test_eval_e2e.py:1224, 1244, 1250`).

Code audit on `master` (`f4fbc2d`) found four concrete sources where guard-digit noise leaks into exact BigReal or BigComplex results:

1. **Raw `BigReal` divisions and negative integer powers bypassing `calc_detail::checked_div`** (`helpers.hpp:180`, 62-digit round + `c * b == a` check):
   - `Calculator::pow(const BigReal &, const BigReal &)` (`src/native/lib/calc/arithmetic.cpp:100-105`), which `OpId::Recip` (`⁻¹`) also calls (`src/native/lib/parser/pub/ops.hpp:1276`): negative integer exponents (`-1`, `-2`, ...) call raw Boost `pow` -> raw division. Explains `pow(int64 min, -1)` (`TODO(#303)`) and all 617 `⁻¹` sweep rows in #303.
   - `to_big(const Rational &)` (`src/native/lib/value.hpp:136-138`): raw `BigReal(n) / BigReal(d)`. Explains `70368744177664÷9223372036854775808-0.00000762939453125` (`1e-80` on 1.90, `1e-72` on 1.83).
   - `Calculator::root(const BigReal &, const BigReal &)` and `newton_root` (`src/native/lib/calc/transcendental.cpp:85-97, 210-226`): `y = -1` enters `newton_root(x, -1)` whose `pow(rounded, -1) == x` check fails due to raw Boost `pow(..., -1)` noise; lines 215, 220, 225 also do raw `BigReal(1) / y`.
   - `src/native/lib/calc/statistic.cpp:87, 163, 241, 247` (`mean`, `median` pair mean, `var`): raw `acc / BigReal(n)` and `ss / BigReal(n)`.
   - `src/native/lib/eval/closed_forms.cpp:835, 845, 861-862`: raw `BigReal(1) / acc`, `geometric_closed`, and `CppRat::convert_to<BigReal>()` (raw `BigReal` division on `numerator / denominator`).
   - `src/native/lib/calc/transcendental.cpp:201` (`Calculator::log(BigReal, BigReal)`): raw `log(a) / log(b)` leaves `log(2^{64}, 2)` at `63.9999...9991`.
2. **Unchecked `BigReal` roots:** `newton_root` (`transcendental.cpp:95-96`) verifies `pow(rounded, n) == x`, whereas `Calculator::sqrt(const BigReal &)` (`transcendental.cpp:178`) and `Calculator::cbrt(const BigReal &)` (`transcendental.cpp:184`) return raw Boost `sqrt` / `boost::math::cbrt`.
3. **`BigComplex` formatting through `BigReal`:** `decimal_text(const BigComplex &, int)` (`src/native/lib/value.hpp:233-248`) converts exact `cpp_bin_float_50` components (`9223372036854775807`, `0.5`, `3`) to `BigReal` (`cpp_dec_float`), injecting cross-backend division/multiply noise into held digits. Explains all three `xfail` tests (`test_eval_e2e.py:1221, 1241, 1247`).
4. **Repeating-decimal double-reciprocal fallback:** In `1÷(1÷(12000000000000000000÷2))-6000000000000000000` (`6e-54` on 1.90, `0` on 1.83) and `1÷(1÷(12000000000000000000÷16))`, the intermediate `1/6e18` is a cut repeating decimal, so `c * b == a` fails even though `1/b` is within `1e-72` relative of the integer `6e18`. `Calculator::mul` already calls `snap_integer` (`arithmetic.cpp:87`, 62 digits) for cut operands (`(1/3)^{40}*3^{41}`), whereas `checked_div` currently does not.

## Verified new cases (Boost 1.83 vs Boost 1.90 on `f4fbc2d` / `e4cc7e6`, 2026-12-03)

Tier 1 (pure Boost 1.85+ regressions: exact on Boost 1.83, wrong on Boost 1.90):

| Input | Expected | Boost 1.83 | Boost 1.90 | Site |
|---|---|---|---|---|
| (1÷(2^{63}))-(2^{63})^{-1} | 0 | 0 | -1.336e-92 | arithmetic.cpp:104 (`pow(-1)`) |
| (5^{20})^{-2}-(1÷(5^{40})) | 0 | 0 | 1.666e-101 | arithmetic.cpp:104 (`pow(-2)`) |
| (2^{63})⌄(-1)-(1÷2^{63}) | 0 | 0 | 7.2369e-92 | transcendental.cpp:85 (`newton_root(x,-1)`) |
| ((1/2^{40})²)⌄2-(1/2^{40}) | 0 | 0 | 1e-88 | value.hpp:137 (`to_big(Rational)`) |
| 3+10^{20}i (held digits) | 3+1e+20i | 3+1e+20i | 3.000...0001+1e+20i | value.hpp:234 (`decimal_text(BigComplex)`) |
| 10^{30}+3i (held digits) | 1e+30+3i | 1e+30+3i | 1e+30+3.000...0001i | value.hpp:234 (`decimal_text(BigComplex)`) |
| 1/2+9007199254740993i (held) | 0.5+9007199254740993i | 0.5+9007199254740993i | 0.500...0006161212+9007199254740993i | value.hpp:234 (`decimal_text(BigComplex)`) |
| 9223372036854775807+0.5i (held) | 9223372036854775807+0.5i | 9223372036854775807+0.5i | both parts noisy | value.hpp:234 (`decimal_text(BigComplex)`) |

Tier 2 (wrong on both Boost 1.83 and Boost 1.90, wrong value changed by the Boost 1.85+ guard-limb change):

| Input | Expected | Boost 1.83 | Boost 1.90 | Site |
|---|---|---|---|---|
| var([10^{20},10^{20},10^{20}]) | 0 | 1.5e-104 | 1.5e-112 | statistic.cpp:241 |
| var([3^{40},3^{40},3^{40}]) | 0 | 2.217984e-106 | 1.5e-112 | statistic.cpp:241 |
| var([10^{20},10^{20}+3,10^{20}+6,10^{20}+9])-15 | 0 | -1.5e-71 | -1e-72 | statistic.cpp:247 |
| mean([10^{20},10^{20},10^{20}])-10^{20} | 0 | -1e-52 | -1e-56 | statistic.cpp:163 |
| √((2^{63})²)-2^{63} | 0 | -2.941e-52 | 1e-56 | transcendental.cpp:178 (`sqrt`) |
| √((1/2^{40})²)-(1/2^{40}) | 0 | 1.34e-85 | 1e-88 | transcendental.cpp:178 (`sqrt`) |
| ³√((10^{20})³)-10^{20} | 0 | -2.19343664e-48 | 1.189e-53 | transcendental.cpp:184 (`cbrt`) |
| ³√((2^{30})³)-2^{30} | 0 | 1.747305e-58 | 3e-64 | transcendental.cpp:184 (`cbrt`) |
| 1÷(1÷(3*10^{20}))-3*10^{20} | 0 | 3e-48 | 3e-52 | checked_div repeating fallback |
| 1÷(1÷(7*10^{20}))-7*10^{20} | 0 | 1.4e-47 | 7e-52 | checked_div repeating fallback |
| (10^{20}÷3)+(10^{20}÷3)+(10^{20}÷3)-10^{20} | 0 | -1e-52 | -1e-56 | repeating sum (out of scope) |

## Approaches

- **Approach A (Recommended): Repair exact BigReal ops at the source + format BigComplex directly.**
  - Share `calc_detail::checked_div` (`round_at_right_digits` + exact `c * b == a`) across every BigReal division site: `Calculator::div` (already), `to_big(const Rational &)`, `Calculator::pow(BigReal, negative integer)` (which also fixes `OpId::Recip` `⁻¹`), `Calculator::root` (negative integer degree via `pow`/`checked_div`, plus `checked_div(1, y)`), `statistic.cpp` (`mean`, `median`, `var`), and `closed_forms.cpp`.
  - Apply the same 62-digit round + exactness verification (`c * c == a`, `c * c * c == a`, `pow(c, n) == x` without string conversion) to `Calculator::sqrt`, `Calculator::cbrt`, and `newton_root` (scoped per Boost 1.83 vs 1.90 classification).
  - Format `BigComplex` components directly on `BigComplexComponent` (`cpp_bin_float_50`) in `decimal_text(const BigComplex &, int)` instead of converting through `BigReal` (`cpp_dec_float`), removing the cross-backend conversion noise on exact binary components.
  - Tradeoffs: zero risk of false zero-cancellation on distinct values (`#288`'s `10^{60}+1/2` and `3+10^{-60}` remain exact); preserves 62+ held digits for non-exact chains (`exp(1000)`, `test_bigreal_close_results`); consistent across Boost 1.83 and Boost 1.90. Inherently repeating sums like `(10^{20}÷3)+(10^{20}÷3)+(10^{20}÷3)-10^{20}` keep decimal rounding error (#275).
- **Approach B: Round every BigReal op to 50 or 62 digits (or switch BigReal to `cpp_bin_float`).**
  - Switching `BigReal` to `cpp_bin_float` breaks decimal exactness (`0.1`, `1e-400`), violating TCalc's documented BigReal contract (`docs/user-manual.md:184`).
  - Blindly rounding every BigReal op to 50 digits breaks `#288`'s held-digit tests (`(2*10^{60}+1)/2`, `((3+10^{-60})*7)/7`, `test_bigreal_close_results` at `1e-72`) and introduces double-rounding drift on chained ops (`exp(1000)` drops from `1e-64` to `1e-50`).
- **Approach C: Approach A + relative zero-cancellation in `Calculator::sub` / `Calculator::add` at 62 digits.**
  - Would also turn repeating sums like `(10^{20}÷3)+(10^{20}÷3)+(10^{20}÷3)-10^{20}` into `0`, but silently collapses genuinely distinct values within `1e-62` relative (`(1+10^{-63})-1`, `e^{10^{-65}}-1`) to `0`, contradicting `#288`'s invariant that subtraction and `snap_integer` never snap nonzero values to zero.

## Decisions (Approved 2026-12-04)

1. **Approach A selected:** Repair exact BigReal ops at the source (`checked_div` + root exactness verification) and format `BigComplex` components directly on `cpp_bin_float_50` without converting through `BigReal`. Rejects Approach B (global rounding breaks `#288` held-digit precision and `exp(1000)`) and Approach C (relative zero-cancellation in `add`/`sub` collapses genuinely distinct values to zero).
2. **Option 2a selected (`snap_integer` fallback in `checked_div`):** When `c * b == a` fails, `checked_div` computes `s = snap_integer(q)` and returns `s` only when `s != q && (q * b != a || b != round_bigreal(b))` (preserving exact >62-digit quotients like `(3*10^{71}+1)/10^{71}`, `(1+10^{-63})/1`, and `(2*10^{62}+1)/2` while fixing all 15/15 top-table rows of `#303` and repeating-quotient double-reciprocals).
3. **Option 3a selected (Tier 1 + Tier 2 in scope):** Include both Tier 1 regressions (`pow(-n)`, `to_big(Rational)`, `root`, `closed_forms`, `decimal_text(BigComplex)` with `-0` normalized to `"0"`, `checked_div` `snap_integer` fallback) and Tier 2 guard-noise ops (`statistic.cpp` `mean`/`median`/`var`, `Calculator::sqrt`, `Calculator::cbrt`, `Calculator::log(BigReal, BigReal)`) so every exact BigReal op returns exact `0` / exact held digits on both Boost 1.83 and Boost 1.90. Inherently repeating sums (`(10^{20}÷3)+(10^{20}÷3)+(10^{20}÷3)-10^{20}`) remain out of scope (`#275`).
4. **`decimal_text` digits contract kept:** `decimal_text(BigReal, digits)` and `decimal_text(BigComplex, digits)` keep printing up to `digits` (required by `test_bigreal_close_results` at 100 and `test_bigcomplex_exact_held_digits` at 75; UI uses `RESULT_DIGITS = 20`), eliminating guard noise at the op sources and by formatting `BigComplexComponent` directly rather than capping `decimal_text` at 50 digits.
