# Exact BigReal Results and Held Digits Under Boost 1.85+ Guard Limbs (#303) Implementation Plan

**Goal:** Eliminate Boost 1.85+/1.90 `cpp_dec_float` guard-limb noise across all exact `BigReal` operations (Tier 1 and Tier 2) and `BigComplex` held-digit formatting, re-enable all 4 suppressed `#303` tests, and achieve identical exact results on both Boost 1.83 and Boost 1.90.

**Architecture:** Repair exact operations at their source using a single shared 62-digit rounding + verification primitive (`kBigRealRightDigits`, `round_bigreal`, `snap_integer`, `checked_div`) hoisted cleanly to `src/native/lib/value.hpp` (no circular includes, re-exported in `calc_detail`), and format `BigComplex` directly on `BigComplexComponent` (`cpp_bin_float_50`) without converting through `BigReal` (`cpp_dec_float`).

**Tech Stack:** C++20, Boost.Multiprecision (`cpp_dec_float_50`, `cpp_bin_float_50`), pybind11 (`calc_native`), Python 3.14 / pytest, `scripts/probe` (`--vs` against Boost 1.83 worktree).

**Spec:** [docs/superpowers/specs/2026-12-03-boost-190-guard-limb-design.md](../specs/2026-12-03-boost-190-guard-limb-design.md)

## Review Focus

The five highest-risk invariants to verify during review and implementation:

1. **Zero false zero-cancellation or `#288` precision loss:** `snap_integer` never snaps to `0`, and values like `(2*10^{60}+1)/2`, `((3+10^{-60})*7)/7`, `(1+10^{-63})-1`, and `test_bigreal_close_results` (100 digits) remain completely intact.
2. **Header dependency cleanliness (`value.hpp` vs `helpers.hpp`):** Hoisting `round_bigreal`, `snap_integer`, and `checked_div` into `value.hpp` introduces no circular includes and lets `to_big(Rational)`, `closed_forms.cpp`, `arithmetic.cpp`, `transcendental.cpp`, and `statistic.cpp` share one implementation with zero duplication.
3. **`round_bigreal` edge safety:** Non-finite (`inf`, `-inf`, `nan`), `0`, and extreme-exponent `BigReal` values never overflow `shift` or corrupt results in `scalbn(round(scalbn(v, shift)), -shift)`.
4. **Negative integer `BigReal` powers and roots:** `Calculator::pow(BigReal, negative integer)` and `Calculator::root(BigReal, negative integer)` handle `INT_MIN` / huge exponents / negative bases / zero-underflow / overflow safely without UB or regressions.
5. **Direct `BigComplexComponent` formatting in `decimal_text(BigComplex, digits)`:** Exact binary components (`9223372036854775807`, `0.5`, `3`, `1e+20`) format cleanly at both `digits = 0` and `digits = 75` / `20`, while non-binary-exact components (such as `0.1+10^{20}i`, `atanh(10^{400}+i)`) and `inf`/`nan`/signed-zero formatting stay clean and match all existing Python and native tests.

## File Structure

- **Modify:** `src/native/lib/value.hpp`: Add `kBigRealRightDigits`, `round_bigreal`, `snap_integer`, `checked_div` (Option 2a: `c * b == a` then `snap_integer(q)` fallback); route `to_big(const Rational &)` through `checked_div`; refactor `decimal_text` via a shared `detail::format_float` template so `decimal_text(const BigComplex &, int)` formats `BigComplexComponent` directly without `BigReal` conversion.
- **Modify:** `src/native/lib/calc/internal/helpers.hpp`: Re-export `tcalc::kBigRealRightDigits`, `tcalc::round_bigreal`, `tcalc::snap_integer`, `tcalc::checked_div` into `calc_detail` (deleting the duplicate definitions).
- **Modify:** `src/native/lib/calc/arithmetic.cpp`: Update `Calculator::pow(const BigReal &, const BigReal &)` so negative integer exponents compute `checked_div(BigReal(1), a)` (for `-1`) or `checked_div(BigReal(1), pow(a, -snapped))` (when finite and nonzero, falling back to `pow(a, snapped)` on extreme overflow/underflow).
- **Modify:** `src/native/lib/calc/transcendental.cpp`: Verify `Calculator::sqrt(const BigReal &)` (`c * c == a`) and `Calculator::cbrt(const BigReal &)` (`c * c * c == a`) via `round_bigreal`; update `newton_root` to verify via `round_bigreal(z)` (no string allocation) and require positive `n`; update `Calculator::root(const BigReal &, const BigReal &)` to route `n == 1`, `n == 2`, `n == 3`, negative integer `n` (`checked_div(1, positive_root)`), and raw `BigReal(1) / y` through `checked_div`.
- **Modify:** `src/native/lib/calc/statistic.cpp`: Route all 4 `BigReal` divisions (`mean_pair`, `mean_scalar`, `variance_scalar` mean and final division) through `calc_detail::checked_div`.
- **Modify:** `src/native/lib/eval/closed_forms.cpp`: Add `cpp_rat_to_big` using `tcalc::checked_div`, and route `big_pow` negative reciprocal (`line 835`) and `BigReal` `geometric_closed` division (`line 845`) through `tcalc::checked_div`.
- **Modify:** `src/native/tests/unit/test_eval.cpp`, `src/native/tests/unit/test_arithmetic.cpp`, `src/native/tests/unit/test_transcendental.cpp`, `src/native/tests/unit/test_statistic.cpp`: Re-enable `pow(int64 min, -1)` in `test_eval.cpp` (remove `TODO(#303)`) and add native unit tests for `checked_div`, `to_big(Rational)`, negative BigReal `pow`, `sqrt`/`cbrt`/`root`, `mean`/`median`/`var`, and `decimal_text(BigComplex)`.
- **Modify:** `tests/py/e2e/test_eval_e2e.py`: Remove all 3 `xfail(#303)` markers (`lines 1224, 1244, 1250`) and add e2e regression rows covering Tier 1 and Tier 2 `#303` cases (using flat-op syntax, never LaTeX except `a^{b}`).
- **Modify:** `docs/superpowers/findings/boost-190-guard-limb.md`: Record the final verified fix and Boost 1.83 vs Boost 1.90 differential test results using `scripts/probe eval ... --vs`.

## Task 1: Hoist shared `round_bigreal`, `snap_integer`, `checked_div` and fix `to_big` + `decimal_text(BigComplex)` in `value.hpp`

**Files:**
- Modify: `src/native/lib/value.hpp`
- Modify: `src/native/lib/calc/internal/helpers.hpp`

- [ ] **Step 1: Add `kBigRealRightDigits`, `round_bigreal`, `snap_integer`, `checked_div` to `src/native/lib/value.hpp`**

In `src/native/lib/value.hpp` (in `namespace tcalc`, right before `to_big`):
- Define `inline constexpr int kBigRealRightDigits = 62;`.
- Define `round_bigreal(const BigReal &v)`:
  - Guard `if (v == 0 || !isfinite(v)) return v;` (avoids `order()` / `scalbn` issues on zero or non-finite values).
  - Compute `const auto shift = kBigRealRightDigits - 1 - v.backend().order();` and return `scalbn(round(scalbn(v, shift)), -shift)`.
- Move `snap_integer(const BigReal &v)` from `helpers.hpp` (preserving `#288` behavior: never snaps to `0`, using `static const BigReal resolution = scalbn(BigReal(1), -kBigRealRightDigits);`, with `if (!isfinite(v)) return v;`).
- Move `checked_div(const BigReal &a, const BigReal &b)` from `helpers.hpp` and apply Option 2a, preserving exact >62-digit quotients (`q * b == a`, e.g. `test_arithmetic.cpp:165-169`, `(1+10^{-63})/1`, `(2*10^{62}+1)/2`):
  ```cpp
  inline BigReal checked_div(const BigReal &a, const BigReal &b) {
      BigReal q = a / b;
      if (q == 0 || !boost::multiprecision::isfinite(q)) {
          return q;
      }
      BigReal c = round_bigreal(q);
      if (c != q && c * b == a) {
          return c;
      }
      BigReal s = snap_integer(q);
      if (s != q && (q * b != a || b != round_bigreal(b))) {
          return s;
      }
      return q;
  }
  ```
- Update `to_big(const Rational &r)` (`value.hpp:136-138`):
  - If `r.denominator() == 1`, return `BigReal(r.numerator())` directly; else return `checked_div(BigReal(r.numerator()), BigReal(r.denominator()))`.

- [ ] **Step 2: Format `BigComplex` directly on `BigComplexComponent` in `value.hpp`**

In `src/native/lib/value.hpp` (`lines 200-248`):
- Extract `detail::format_float<Float>(const Float &v, int digits)`:
  - Guard `if (v == 0) return "0";` first so `cpp_bin_float_50` negative zero (`(-1e400)*(0i)`) formats as `"0"` instead of `"-0"`.
  - Compute `std::string text = v.str(digits);` and guard `if (!isfinite(v)) return text;` before `abs(Float(text)) < detail::kScientificFrom`.
  - When `abs(Float(text)) >= detail::kScientificFrom`, return `v.str(detail::significant_digits(text))`.
- Have `decimal_text(const BigReal &b, int digits)` call `detail::format_float(b, digits)`.
- Have `decimal_text(const BigComplex &c, int digits)` format `c.real()` and `c.imag()` directly via `detail::format_float(c.real(), digits)` and `detail::format_float(c.imag(), digits)` without constructing intermediate `BigReal` values (checking `im == 0`, `re == 0`, `im > 0`, and `imag == "1" || imag == "-1"` directly on `BigComplexComponent`).

- [ ] **Step 3: Deduplicate `src/native/lib/calc/internal/helpers.hpp`**

In `src/native/lib/calc/internal/helpers.hpp`:
- Include `"value.hpp"` (or verify already included transitively; include explicitly per include-what-you-use).
- Replace the duplicate definitions of `kBigRealRightDigits`, `snap_integer`, and `checked_div` (`lines 77-95, 178-190`) with `using tcalc::checked_div;`, `using tcalc::kBigRealRightDigits;`, `using tcalc::round_bigreal;`, `using tcalc::snap_integer;`.

## Task 2: Route `pow`, `sqrt`, `cbrt`, `root`, `statistic`, and `closed_forms` through exact helpers

**Files:**
- Modify: `src/native/lib/calc/arithmetic.cpp`
- Modify: `src/native/lib/calc/transcendental.cpp`
- Modify: `src/native/lib/calc/statistic.cpp`
- Modify: `src/native/lib/eval/closed_forms.cpp`

- [ ] **Step 1: Update `Calculator::pow(const BigReal &, const BigReal &)` in `arithmetic.cpp`**

In `src/native/lib/calc/arithmetic.cpp:100-105`:
- Compute `const BigReal exp = calc_detail::snap_integer(b);`.
- When `exp < 0 && boost::multiprecision::isfinite(exp) && calc_detail::whole(exp)` (explicit `isfinite` guard because Boost's `floor(-inf) == -inf`):
  - If `exp == -1`, return `calc_detail::checked_div(BigReal(1), a)`.
  - Compute `const BigReal denom = pow(a, -exp);`.
  - If `denom != 0 && boost::multiprecision::isfinite(denom)`, return `calc_detail::checked_div(BigReal(1), denom)`.
- Otherwise return `pow(a, exp)`.
(This fixes `pow(int64 min, -1)`, `(5^{20})^{-2}`, `(1÷2^{63})-(2^{63})^{-1}`, and all `OpId::Recip` `⁻¹` cases.)

- [ ] **Step 2: Update `sqrt`, `cbrt`, `log`, `newton_root`, and `root` in `transcendental.cpp`**

In `src/native/lib/calc/transcendental.cpp`:
- `Calculator::sqrt(const BigReal &a)`:
  - `const BigReal r = sqrt(a);`
  - `const BigReal c = calc_detail::round_bigreal(r);`
  - `return (c != r && c * c == a) ? c : r;`
- `Calculator::cbrt(const BigReal &a)`:
  - `const BigReal r = boost::math::cbrt(a);`
  - `const BigReal c = calc_detail::round_bigreal(r);`
  - `return (c != r && c * c * c == a) ? c : r;`
- `Calculator::log(const BigReal &a, const BigReal &b)` (`line 201`):
  - Replace raw `log(a) / log(b)` with `calc_detail::checked_div(log(a), log(b))` (fixes `log(2^{64}, 2) == 64` and `log(x, x) == 1`).
- `newton_root(const BigReal &x, int n)` (called only with `x > 0`, finite, and `n >= 2`):
  - Use `calc_detail::checked_div(BigReal(1), BigReal(n))` for the initial `guess = pow(x, ...)`.
  - Pass binary stopping precision `constexpr int kRootNewtonBits = 220;` (`2^{-219} ~ 1.2e-66 < 10^{-62}`) to `newton_raphson_iterate` instead of `std::numeric_limits<BigReal>::digits` (which is 50 decimal digits, interpreted by Boost as 50 binary bits).
  - Verify exactness with `calc_detail::round_bigreal(z)` (`pow(rounded, n) == x ? rounded : z`) instead of string allocation `BigReal(z.str(50))`.
- Helper `positive_int_root(const Calculator &calc, const BigReal &x, int n)` (precondition `x >= 0`, `n >= 1`):
  - If `x == 0 || n == 1 || !boost::multiprecision::isfinite(x)`: return `x` (avoids `0/0` in `newton_root` and `inf - inf = nan`).
  - `n == 2` -> `calc.sqrt(x)`
  - `n == 3` -> `calc.cbrt(x)`
  - otherwise -> `newton_root(x, n)`
- `Calculator::root(const BigReal &x, const BigReal &y)`:
  - Replace raw `BigReal(1) / y` on lines 215, 220, 225 with `calc_detail::checked_div(BigReal(1), y)`.
  - For `x < 0`: keep `m = checked_div(BigReal(1), y); if (snapped_whole(m)) return this->pow(x, m);` and `require(odd_integer(y));`; when `n = as_int(snap_integer(y))` and `n != std::numeric_limits<int>::min()`, compute `r = positive_int_root(*this, -x, n > 0 ? n : -n)` on **`-x`** and return `n > 0 ? -r : -calc_detail::checked_div(BigReal(1), r)`.
  - For `x >= 0`: when `n = as_int(snap_integer(y))` and `n != std::numeric_limits<int>::min()`, compute `r = positive_int_root(*this, x, n > 0 ? n : -n)` and return `n > 0 ? r : calc_detail::checked_div(BigReal(1), r)`.

- [ ] **Step 3: Update `statistic.cpp` and `closed_forms.cpp`**

In `src/native/lib/calc/statistic.cpp`:
- Add `#include "calc/internal/helpers.hpp"` (required for `calc_detail::checked_div`).
- `mean_pair` (`line 87`): add `else if constexpr (std::is_same_v<T, BigReal>) return calc_detail::checked_div(a + b, BigReal(kPairMeanDivisor));`.
- `mean_scalar` (`line 163`): add `else if constexpr (std::is_same_v<T, BigReal>)` using `calc_detail::checked_div(acc, BigReal(static_cast<long long>(n)))`.
- `variance_scalar` (`lines 241, 247`): replace both raw `BigReal` divisions with `calc_detail::checked_div(...)`.

In `src/native/lib/eval/closed_forms.cpp`:
- Add helper `cpp_rat_to_big(const CppRat &r)`: returns `BigReal(numerator(r))` when `denominator(r) == 1`, else `tcalc::checked_div(BigReal(numerator(r)), BigReal(denominator(r)))`, and use it at lines `861-862` instead of `r.convert_to<BigReal>()` / `c.convert_to<BigReal>()`.
- `big_pow` (`line 835`): `return neg ? tcalc::checked_div(BigReal(1), acc) : acc;`.
- `geometric_closed` (`line 845`): add `if constexpr (std::is_same_v<T, BigReal>) return tcalc::checked_div(c * (r * r_b - r_a), r - BigReal(1));`.

## Task 3: Re-enable suppressed `#303` tests and add unit + e2e coverage

**Files:**
- Modify: `src/native/tests/unit/test_eval.cpp`
- Modify: `src/native/tests/unit/test_arithmetic.cpp`
- Modify: `src/native/tests/unit/test_transcendental.cpp`
- Modify: `src/native/tests/unit/test_statistic.cpp`
- Modify: `tests/py/e2e/test_eval_e2e.py`

- [ ] **Step 1: Re-enable suppressed tests**

- Uncomment `pow(int64 min, -1) is exact in BigReal` in `src/native/tests/unit/test_eval.cpp:778-780` and delete the `TODO(#303)` comment.
- Remove the 3 `xfail(reason="#303: ...")` marks in `tests/py/e2e/test_eval_e2e.py:1224, 1244, 1250`.

- [ ] **Step 2: Add targeted native unit tests**

- `test_arithmetic.cpp`: `checked_div` exact quotients (`1 / 2^63`, `1 / 2^40`), `snap_integer` double-reciprocal (`1 / (1 / 6e18)`), negative integer `pow` (`pow(BigReal("1e20") / 2, -2)`, `pow(int64 min, -1)`, `pow(BigReal(2), -inf)`), and exact >62-digit non-snapping guards (`(3*10^71+1)/10^71`, `(1+10^-63)/1`, `(2*10^62+1)/2`, `(2*10^60+1)/2`, `((3+10^-60)*7)/7`).
- `test_transcendental.cpp`: `sqrt((2^63)^2) == 2^63`, `sqrt((1/2^40)^2) == 1/2^40`, `cbrt((10^20)^3) == 10^20`, `cbrt((2^30)^3) == 2^30`, `root(2^63, -1) == checked_div(1, 2^63)`, `root(-8, -3)`, `root(0, 4)`, and `log(BigReal(2^64), BigReal(2)) == 64`.
- `test_statistic.cpp`: `mean([10^20, 10^20, 10^20]) == 10^20`, `var([10^20, 10^20, 10^20]) == 0`, `var([10^20, 10^20+3, 10^20+6, 10^20+9]) == 15`.
- `test_eval.cpp`: `to_big(Rational)` exact decimal quotients and `decimal_text(BigComplex, 0)` / `decimal_text(BigComplex, 75)` exact components (`9223372036854775807+0.5i`, `3+10^20i`, `10^30+3i`, and negative-zero `(-1e400)*(0i)` -> `"0"`).

- [ ] **Step 3: Add e2e regression rows in `tests/py/e2e/test_eval_e2e.py`**

Add parametrized flat-op rows (no LaTeX macros) covering Tier 1 and Tier 2 cases from `#303`:
- `(1024÷9223372036854775808)⁻¹-9007199254740992` -> `0`
- `1÷(1÷(12000000000000000000÷2))-6000000000000000000` -> `0`
- `(1÷(2^{63}))-(2^{63})^{-1}` -> `0`
- `(5^{20})^{-2}-(1÷(5^{40}))` -> `0`
- `(2^{63})⌄(-1)-(1÷2^{63})` -> `0`
- `((1/2^{40})²)⌄2-(1/2^{40})` -> `0`
- `var([10^{20},10^{20},10^{20}])` -> `0`
- `mean([10^{20},10^{20},10^{20}])-10^{20}` -> `0`
- `√((2^{63})²)-2^{63}` -> `0`
- `³√((10^{20})³)-10^{20}` -> `0`
- `BigComplex` exact held digits (`3+10^{20}i`, `10^{30}+3i`, `1/2+9007199254740993i`, `9223372036854775807+0.5i`).

## Task 4: Build, verify, and update findings

**Files:**
- Modify: `docs/superpowers/findings/boost-190-guard-limb.md`

- [ ] **Step 1: Build and run native + Python test suites**

```bash
make native-build
make native-test
PYTHONPATH=src .venv/bin/python -m pytest -p no:cacheprovider tests/py/e2e/test_eval_e2e.py
```

- [ ] **Step 2: Live probe differential verification against Boost 1.83 (`wt183/src`)**

Run `scripts/probe eval ... --only eval --vs <wt183/src>` across all Tier 1 and Tier 2 cases, verifying every case evaluates to exact `0` / exact held digits on the fixed Boost 1.90 build and confirming zero regressions on existing `#288` / `atanh(10^{400}+i)` / `BigComplex` cases.

- [ ] **Step 3: Format, lint, typecheck, and record findings**

- Run `make cpp-format`, `make py-lint`, `make typecheck` (never run clang-tidy manually; pre-push runs it).
- Append the fix verification summary and probe commands to `docs/superpowers/findings/boost-190-guard-limb.md`.
