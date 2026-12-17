# Direct `<charconv>` Literal Reading Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace `literal.cpp`'s `DecimalParts` parser loop, `cpp_int` `pow10` loop, `stoll` exceptions and `strtod` scans with direct C++20 `<charconv>` (`std::from_chars` on `uint64_t` and `long long`; the double read is back on `strtod` since 2026-12-16, [literal-one-pass-vs-master.md](../findings/literal-one-pass-vs-master.md)) conversions over `std::string_view`, then measure micro, collection and iterated benchmarks against the `5d09a31` baseline with noise controls.

**Architecture:** `tokenize` and `NumberToken` stay untouched. `tcalc::detail::significant_digits` (`src/native/lib/value.hpp`) widens to `std::string_view` (`e` and `E`, zero allocations), and `tcalc::eval::literal_value(std::string_view)` converts directly in one `<charconv>` pass for integers and `double`/scientific/imaginary literals or bounded slice `<charconv>` + `__int128` `kPowersOfTen` lookup for dotted `Rational` literals, lifting imaginary arms via `calc_detail::big_complex`.

**Tech Stack:** C++20 (`CMAKE_CXX_STANDARD 20`, `CMAKE_CXX_EXTENSIONS OFF`, GCC 16, `-Wall -Wextra -Wconversion -Wsign-conversion -Wold-style-cast`), `<charconv>`, `__int128`, Boost.Multiprecision, pytest-benchmark.

**Spec:** `docs/superpowers/specs/2026-12-14-number-token-parts-design.md`

## Global Constraints

- `tokenize`, `NumberToken`, the UI, the expression node, the LaTeX parser, Python production code, history, pickle state and `.pyi` stubs do not change.
- No intermediate parser struct (`DecimalParts`, `LiteralParts`) and no character-by-character string-building loop, `cpp_int` or `stoll` in `src/native/lib/eval/literal.cpp`; `strtod` only for the double read (2026-12-16: libc++ has `from_chars` for `double` only from LLVM 20, which macOS may lack).
- No pointer arithmetic in `src/native/lib/` (`cppcoreguidelines-pro-bounds-pointer-arithmetic`, enforced as an error by `src/native/.clang-tidy`): pass `(view.data(), std::to_address(view.end()))` to `std::from_chars` and slice results with C++20 iterator-pair `std::string_view(first, ptr)` and `std::string_view(ptr, last)` (no `ptr - first` or `ptr + 1`).
- No magic numbers in `src/native/lib/` (`cppcoreguidelines-avoid-magic-numbers`): keep `kExponentClamp` and `constexpr long long kMaxPowerOfTen = 18` as named `constexpr` constants, and build `kPowersOfTen` ($10^0$ to $10^{18}$) from `kDecimalBase` (`src/native/lib/types.hpp`).
- Imaginary construction reuses existing `calc_detail::big_complex` (`src/native/lib/calc/internal/helpers.hpp`), `past_exact_int`, `to_big` and `to_double` (`src/native/lib/value.hpp`).
- No defensive dead `try / catch` fallback without a concrete input (`docs/rules/ai/bugs.md`).
- No commit without showing the diff to the human agent and receiving explicit approval. Never run clang-tidy directly.

## Review Focus

- Subnormal double vs underflow-to-zero boundary (`5e-324` stays `Arm::Double` `5e-324` as `min(5e-324, 1)` requires; `1e-324` underflows double to `0.0` and promotes to `Arm::Big` `BigReal("1e-324")`).
- Dotted zero with huge negative exponent (`0.0e-99999999999999999999` returns `Value{0.0}`, `Arm::Double`, not `BigReal` or `Undefined`).
- 401-digit dotted decimal without `e` (`1` + 400 `'0'`s + `".0"`, #346: the double read reports a range error (`strtod`'s `ERANGE` with an infinite result) and promotes to `Arm::Big` instead of `float inf`).
- Lossy subnormals (`1.2345678901234E-320` and `1.2345678901234e-320` promote to `BigReal`, `1.2345678901234E-320i` promotes to `BigComplex`), while exact shortest-decimal subnormals (`5e-324`, `1e-320`) equal `to_big(d)` and stay `Arm::Double`.
- Direct non-token calls to `literal_value("")` and `literal_value("i")` throw cleanly without out-of-bounds access on `text.back()`.

Each line above is pinned by a test in Task 2.

### Task 1: Snapshot Release baseline from restored `HEAD` (`5d09a31`) `literal.cpp`

**Files:**
- No repository file modified; copies compiled Release baseline artifacts to `/tmp/tcalc-baseline-5d09a31/` before `literal.cpp` changes.

**Interfaces:**
- Consumes: Restored `HEAD` (`5d09a31`) `src/native/lib/eval/literal.cpp` and `src/native/lib/eval/pub/literal.hpp`, plus current `src/native/tools/probe/main.cpp`
- Produces: `/tmp/tcalc-baseline-5d09a31/native_probe` and `/tmp/tcalc-baseline-5d09a31/src/` (`calc_native` Release `.so` + symlinked `tcalc`) ready for side-by-side comparison in Task 3

- [ ] **Step 1: Verify `literal.cpp` and `literal.hpp` match `HEAD` (`5d09a31`)**

Run: `git diff src/native/lib/eval/literal.cpp src/native/lib/eval/pub/literal.hpp`
Expected: empty diff.

- [ ] **Step 2: Build Release module and `native_probe`, then copy baseline binaries to `/tmp/tcalc-baseline-5d09a31`**

Run:
- `make native-build NATIVE_BUILD_TYPE=Release`
- `make native-probe`
- Copy `src/native/build/native/native_probe` to `/tmp/tcalc-baseline-5d09a31/native_probe`, copy `src/calc_native*.so` into `/tmp/tcalc-baseline-5d09a31/src/`, and symlink `src/tcalc` into `/tmp/tcalc-baseline-5d09a31/src/tcalc`.

Expected: `/tmp/tcalc-baseline-5d09a31/native_probe literal 0.5` prints `Rational 1/2`.

### Task 2: Zero-allocation `significant_digits` and direct `<charconv>` `literal_value`

**Files:**
- Modify: `src/native/lib/value.hpp:266-272`
- Modify: `src/native/lib/eval/pub/literal.hpp:1-14`
- Modify: `src/native/lib/eval/literal.cpp`
- Test: `src/native/tests/unit/test_eval.cpp:1251-1364`

**Interfaces:**
- Produces: `inline int tcalc::detail::significant_digits(std::string_view text)` in `src/native/lib/value.hpp`
- Produces: `tcalc::Value tcalc::eval::literal_value(std::string_view text)` in `src/native/lib/eval/pub/literal.hpp` and `src/native/lib/eval/literal.cpp`
- Consumes: `calc_detail::big_complex` (`src/native/lib/calc/internal/helpers.hpp`), `tcalc::past_exact_int`, `tcalc::to_big`, `tcalc::to_double` (`src/native/lib/value.hpp`), `Value read_literal(const char *text)` (`src/native/tests/unit/test_eval.cpp:160`)

- [ ] **Step 1: Add the failing Review Focus test rows to `src/native/tests/unit/test_eval.cpp`**

Add to `literal_cases` (`src/native/tests/unit/test_eval.cpp` around line 1306):

```cpp
{.id = "the smallest subnormal double stays a double",
 .input = "5e-324",
 .expected = Value{5e-324}},
{.id = "a dotted zero with an underflowing exponent past int64 is zero",
 .input = "0.0e-99999999999999999999",
 .expected = Value{0.0}},
```

Add to `literal_arm_cases` (`src/native/tests/unit/test_eval.cpp` around line 1340):

```cpp
{.id = "a nonzero literal below the smallest subnormal is a BigReal",
 .input = "1e-324",
 .expected = Arm::Big},
{.id = "an uppercase E subnormal of 14 digits stays a double",
 .input = "1.2345678901234E-320",
 .expected = Arm::Double},
```

Add the `#346` 401-digit dotted overflow check and direct `""` / `"i"` rejection to the single-case checks (`src/native/tests/unit/test_eval.cpp` around line 1361):

```cpp
// A dotted decimal past double's max without an exponent promotes instead of returning inf (#346).
test_detail::with_case(ctx, "literal_value :: dotted overflow without exponent is a BigReal", [&] {
    const std::string huge = "1" + std::string(400, '0') + ".0";
    EXPECT_EQ(ctx, arm_of(read_literal(huge.c_str())), Arm::Big);
});

test_detail::with_case(ctx, "literal_value :: text that is not a number is rejected", [&] {
    EXPECT_THROWS(ctx, literal_value(""));
    EXPECT_THROWS(ctx, literal_value("i"));
    EXPECT_THROWS(ctx, literal_value("si"));
});
```

- [ ] **Step 2: Build Debug and run `literal_value` tests to verify the red rows fail on original `literal.cpp`**

Run: `make native-build && src/native/build/native/native_tests --case "unit eval :: literal_value" -v`
Expected: FAIL on `an uppercase E subnormal of 14 digits stays a double` (`Arm::Big` instead of `Arm::Double`), `dotted overflow without exponent is a BigReal` (`Arm::Double` `inf` instead of `Arm::Big`), and `literal_value("i")` (returns `Complex(0, 1)` on original `literal.cpp` instead of throwing).

- [ ] **Step 3: Widen `tcalc::detail::significant_digits` to `std::string_view` in `src/native/lib/value.hpp`**

Update `src/native/lib/value.hpp:266-272` to take `std::string_view text`:
- `const std::string_view mantissa = text.substr(0, text.find_first_of("eE"));`
- `const auto last_nz = mantissa.find_last_not_of("0.");`
- If `last_nz == std::string_view::npos`, return `0`; otherwise count ASCII digits `'0'` to `'9'` in `mantissa.substr(0, last_nz + 1)` with zero `std::string` allocations.

- [ ] **Step 4: Update `src/native/lib/eval/pub/literal.hpp` doc comment and implement direct `<charconv>` `literal_value` in `src/native/lib/eval/literal.cpp`**

In `src/native/lib/eval/pub/literal.hpp`:
- Keep `Value literal_value(std::string_view text);` and update the doc comment example from `such as "3i" or "i"` to `such as "3i"` (since `"i"` is a `ConstToken`, not a `NumberToken`).

In `src/native/lib/eval/literal.cpp`:
- Replace `DecimalParts`, `parse_decimal_parts`, `leading_exponent`, `pow10`, `exact_decimal`, `literal_digits_are_zero`, `is_imag_unit_char`, `parse_real` and unused includes (`<boost/multiprecision/cpp_int.hpp>`, `<cctype>`, `<cmath>`, `<cstdlib>`, `<stdexcept>`, `"parser/pub/consts.hpp"`).
- Include `<array>`, `<cerrno>`, `<charconv>`, `<cstddef>`, `<cstdlib>`, `<cstdint>`, `<memory>`, `<string_view>`, `<system_error>`, `<utility>`, and `"calc/internal/helpers.hpp"`.
- Keep `kExponentClamp`, define `constexpr long long kMaxPowerOfTen = 18;` and `constexpr auto kPowersOfTen` ($10^0$ to $10^{18}$ from `kDecimalBase`), plus `constexpr auto kInt64Max = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());`.
- Implement:
  - `read_uint(std::string_view text, std::uint64_t &out)`: initialize `out = 0`, run `std::from_chars(first, last, out)`, return `{std::string_view(ptr, last), ec != std::errc::result_out_of_range && out <= kInt64Max}` (returns remaining unconsumed view `rest` and `true` both when digits fit `int64` and when 0 digits were present before `.` or `e`, so `.5`, `5.`, `1.e5` and `.` work with no special flag).
  - `read_clamped_exponent(std::string_view text, long long &out)`: skip leading `'+'`, run `std::from_chars(first, last, raw)`, return `false` when `ptr != last || ec == std::errc::invalid_argument`, clamp `out` to `[-kExponentClamp, kExponentClamp]` (or `text.starts_with('-') ? -kExponentClamp : kExponentClamp` on `result_out_of_range`), and return `true`.
  - `try_dotted_rational(std::uint64_t whole, bool whole_fits, std::string_view after_dot)`: bail if `!whole_fits`; call `read_uint(after_dot, fraction)` to get `{after_frac, frac_fits}` and `frac_len = static_cast<long long>(after_dot.size() - after_frac.size())`; bail if `!frac_fits`; if `!after_frac.empty()`, require `read_clamped_exponent(after_frac.substr(1), exp)` (`tokenize` puts only `e` or `E` there). Compute `__int128 coeff = fraction` (adding `static_cast<__int128>(whole) * power_of_ten(frac_len)` when `whole != 0`, bailing if `frac_len > kMaxPowerOfTen`), check `power = exp - frac_len` in `[-kMaxPowerOfTen, kMaxPowerOfTen]` and `coeff <= kMaxInt64_128`, and return `Rational` (`power < 0` divides by `power_of_ten(-power)`; `power >= 0` multiplies `coeff * power_of_ten(power)` and checks `<= kMaxInt64_128`).
  - `leading_power(std::string_view number)`: split `mantissa` and optional exponent at `find_first_of("eE")`, parse optional exponent via `read_clamped_exponent`, compute `dot = std::min(mantissa.find('.'), mantissa.size())` and `first_nz = mantissa.find_first_not_of("0.")`, and return `exp + (first_nz < dot ? static_cast<long long>(dot - first_nz) - 1 : -static_cast<long long>(first_nz - dot))`.
  - `real_double_or_big(std::string_view number)`: copy `number` into a `std::string text`, clear `errno`, run `std::strtod(text.c_str(), &stop)`:
    - If `stop` is not the end of `text`: return `Value{BigReal(text)}` (throws Boost's runtime error on non-numbers, which the app shows as `Invalid inputs`).
    - If `errno == ERANGE` and the result is `0.0` or infinite (a subnormal also sets `ERANGE` and stays a double): check `leading = leading_power(number)`; if `leading > BigReal::max_exponent10` throw `CalculatorError(std::string(errmsg::kUndefined), ErrorKind::Invalid)`; if `leading < BigReal::min_exponent10` return `Value{0.0}`; else return `Value{BigReal(text)}`.
    - If `d` is subnormal or `tcalc::detail::significant_digits(number) > std::numeric_limits<double>::digits10`: if `BigReal exact{text}; exact != to_big(d)` return `Value{exact}`.
    - Return `Value{d}`.
  - `lift_imaginary(const Value &real)`: `int64` -> `past_exact_int(real) ? Value{calc_detail::big_complex(BigReal(0), to_big(*i))} : Value{Complex(0.0, to_double(*i))}`; `double` -> `Value{Complex(0.0, *d)}`; `BigReal` -> `Value{calc_detail::big_complex(BigReal(0), std::get<BigReal>(real))}`.
  - `literal_value(std::string_view text)`: peel trailing `'i'`; if `text.empty()` return `Value{BigReal("")}`; run `read_uint(text, whole)` -> `{rest, whole_fits}`; if `rest.empty()` return `whole_fits ? Value{static_cast<std::int64_t>(whole)} : Value{BigReal(std::string(text))}` (wrapped with `lift_imaginary` when `imaginary`); if `!imaginary && rest.starts_with('.')`, try `try_dotted_rational(whole, whole_fits, rest.substr(1))`; otherwise compute `real_double_or_big(text)` (wrapped with `lift_imaginary` when `imaginary`).

- [ ] **Step 5: Format, build Debug, and run native + 6 Python e2e checks + lint/typecheck**

Run:
- `make cpp-format`
- `make native-build && make native-test`
- Each of the 6 e2e files in its own pytest process (`PYTHONPATH=src .venv/bin/python -m pytest -q <file>`):
  1. `tests/py/e2e/test_eval_e2e.py`
  2. `tests/py/e2e/test_reductions_e2e.py`
  3. `tests/py/e2e/test_collection_bindings.py`
  4. `tests/py/e2e/ui/test_format_result_e2e.py`
  5. `tests/py/e2e/ui/test_controller_status.py`
  6. `tests/py/e2e/ui/test_history.py`
- `make py-lint && make typecheck`

Expected: zero compiler warnings, all native tests pass, all 6 Python e2e suites pass, ruff and mypy pass.

### Task 3: Controlled Release benchmarks (baseline vs Approach 1) and findings update

**Files:**
- Modify: `docs/superpowers/findings/literal-reading.md`

**Interfaces:**
- Consumes: `/tmp/tcalc-baseline-5d09a31/` from Task 1 and Release build of Task 2
- Produces: Recorded baseline (`HEAD` `5d09a31`) vs Approach 1 Release tables (including unchanged `Tokenize` control groups) in `docs/superpowers/findings/literal-reading.md`

- [ ] **Step 1: Build Release in the main workspace for Approach 1**

Run: `make native-build NATIVE_BUILD_TYPE=Release && make native-probe`
Expected: Release `calc_native` and `native_probe` built cleanly.

- [ ] **Step 2: Run micro, collection, and iterated benchmarks on both Release builds (with Tokenize control groups)**

Run against `/tmp/tcalc-baseline-5d09a31` (`PYTHONPATH=/tmp/tcalc-baseline-5d09a31/src`) and main workspace (`PYTHONPATH=src`), saving JSON output to `/tmp/`:
1. `<side_probe> literal 123 0.5 3.14159 1.5e-5 2.5e3 1e5 1e-3 5e-324 1e400 0.5i 1.5e-5i 0.1000000000000000000 0.1234567890123456789012 --time 1000000`
2. `.venv/bin/python -m pytest tests/benchmark/perf/test_collection_pipeline.py -k "test_tokenize_collection_scalar or test_collection_e2e_scalar or (test_collection_aggregation_hot and mean and (decimal or int))" --benchmark-json=/tmp/<side>_collection.json -q`
3. `.venv/bin/python -m pytest tests/benchmark/perf/test_iterated_pipeline.py -k "literal" --benchmark-json=/tmp/<side>_iterated.json -q`

Remove `/tmp/tcalc-baseline-5d09a31` and `/tmp/*_collection.json` `/tmp/*_iterated.json` after recording.

- [ ] **Step 3: Restore Debug build in the main workspace and record findings**

Run: `make native-build`
Update `docs/superpowers/findings/literal-reading.md` with the exact commands, commit `5d09a31`, and side-by-side Release medians (including the `Tokenize` control groups). Show the complete diff to the human agent and wait for review/commit instructions.

### Task 4: The short double (Clinger's fast path) (2026-12-16)

Spec step 3. Builds on `read_uint`, `read_clamped_exponent`, `kPowersOfTen` and `try_dotted_rational` in `src/native/lib/eval/literal.cpp`; adds the two-field `Decimal{coeff, power}` return (approved by the human agent, 2026-12-16).

**Files:**
- Modify: `src/native/lib/eval/literal.cpp`
- Test: `src/native/tests/unit/test_eval.cpp` (`literal_cases`)
- Modify: `docs/superpowers/findings/literal-one-pass-vs-master.md`

- [ ] **Step 1: Pin the double values at the fast path's edges**

Add rows to `literal_cases`, each with its double as expected (exact equality): `1e22`, `1e-22`, `1e23` (past the edge), `123456789012345e-22`, `999999999999999e22`, `1234567890123456e-5` (16 digits, past the fast path), `0.5i`, `2.5e-3i`.

Run: `make native-build && make native-test`
Expected: all pass on the `strtod` reader; they pin the bits the fast path must keep.

- [ ] **Step 2: Split the decimal reading out of `try_dotted_rational` and add the fast path**

`std::optional<Decimal> read_dotted_decimal(std::int64_t whole, std::string_view after_dot)`; `std::optional<Rational> exact_rational(Decimal)`; in `literal_value`, which tells a dotted literal from an exponent-only one once (the human agent saw the fraction read without a dot and the nested flow; a Gemini review confirmed them, 2026-12-17), the `Rational` for a dotted non-imaginary literal, then `coeff < 10^15 && |power| <= 22` as a double from a `constexpr` table of $10^0$ to $10^{22}$, then `real_double_or_big`.

Run: `make native-build && make native-test && PYTHONPATH=src .venv/bin/python -m pytest -q tests/py/e2e/test_eval_e2e.py`
Expected: all pass, no build warning.

- [ ] **Step 3: Measure**

Run on a Release build: `scripts/native_probe literal 1e16 1e5 1e-3 2.5e18 3.14159e-20 5e-324 1e-320 1e400 1e-400 0.5i 1.5e-5i 0.1234567890123456789012 123 0.5 3.14159 --time 1000000`
Expected: the fast-path rows (`1e16`, `1e5`, `1e-3`, `0.5i`, `1.5e-5i`) below the `strtod` reader's; the others unchanged. Record the table in the findings, then restore the Debug build.

### Task 5: The precision escape without BigReal (2026-12-17)

Spec step 4, precision escape. Builds on `detail::shortest_decimal` (`src/native/lib/value.hpp`) and `leading_power` in `src/native/lib/eval/literal.cpp`; adds `same_decimal`, approved by the human agent (2026-12-17).

**Files:**
- Modify: `src/native/lib/eval/literal.cpp`
- Test: `src/native/tests/unit/test_eval.cpp` (`literal_cases`)
- Modify: `docs/superpowers/findings/literal-one-pass-vs-master.md`

- [ ] **Step 1: Pin literals written unlike their shortest decimal**

Add rows: `0.5e-323` is `5e-324` (a subnormal with another exponent), `0.00000000000000012345` is `1.2345e-16` (leading zeros past 15 digits).

Run: `make native-build && make native-test`
Expected: all pass on the `BigReal` check.

- [ ] **Step 2: Compare the literal with the double's shortest decimal in place**

`bool same_decimal(std::string_view a, std::string_view b)`: equal `leading_power` and equal significant digits; `real_double_or_big` promotes to `BigReal(text)` when it is false.

Run: `make native-build && make native-test` and the five literal e2e files
Expected: all pass, no build warning.

- [ ] **Step 3: Measure**

The Task 4 `native_probe literal` command on a Release build.
Expected: `5e-324`, `1e-320` and `0.1234567890123456789012` below their Task 4 times; the others unchanged. Record the table in the findings, then restore the Debug build.

### Task 6: Literals past a double's digits, and the checks no token reaches (2026-12-17)

Spec step 4. Builds on `mantissa_digits`, `leading_power` and the range escape of `real_double_or_big` in `src/native/lib/eval/literal.cpp`; approved by the human agent (2026-12-17) after a branch coverage run (`gcov -b` over `native_tests` built with `--coverage`).

**Files:**
- Modify: `src/native/lib/eval/literal.cpp`
- Test: `src/native/tests/unit/test_eval.cpp` (`literal_cases`, `past BigReal's range`)
- Modify: `docs/superpowers/findings/literal-one-pass-vs-master.md`

- [ ] **Step 1: Pin the edges**

Rows: `9223372036854775807.5` is `BigReal` (the coefficient check past int64, reached by no test before), `30000000000000004e-17` is the double `0.30000000000000004`, `300000000000000041e-18` is `BigReal("0.300000000000000041")`, `1.23456789012345678e-9999999999999999999999` is `0.0`; `1.23456789012345678e9999999999999999999999` throws; `#` throws (a one-symbol token reaches the empty-exponent check of `read_clamped_exponent`, reached by no test before); `1.2345678901234567e-30` is the double (17 digits around a dot); `18446744073709551616.0` is the double `2^64` (added after Step 5 found it promoted).

Run: `make native-build && make native-test`
Expected: all pass on the current reader.

- [ ] **Step 2: Count the significant digits once and take the short way past 17**

`mantissa_digits(number)` gives an empty range for a zero; the count is its `std::ranges::distance`. Past `max_digits10`, with a non-zero digit below its units (`leading_power < digits - 1`), the literal goes to the range rule and `BigReal(text)` without `strtod`; the range escape shares that rule (`big_in_range`). An integer-valued literal keeps `strtod`: `to_chars` writes an integer-valued double in full. The precision escape uses the same count. `same_decimal` becomes `same_digits`, without the leading power. Removed, no token reaches them: the `nullopt` on a bad exponent in `read_dotted_decimal`, `!text.empty()` in `literal_value`. `ec == invalid_argument` in `read_clamped_exponent` stays: `scripts/native_probe literal "#" "$"` shows one-symbol tokens reach it, and without it `#` would read as `0.0`.

Run: `make native-build && make native-test` and the five literal e2e files
Expected: all pass, no build warning.

- [ ] **Step 3: Measure**

The Task 4 `native_probe literal` command on a Release build, plus `300000000000000041e-18` and `30000000000000004e-17`.
Expected: `0.1234567890123456789012` below its Task 5 time; the others unchanged.

- [ ] **Step 3b: Review fixes (gemini-4-neon-high, 2026-12-17, approved by the human agent)**

`read_uint` becomes `read_int` on `std::int64_t` (no `kInt64Max`, no casts); `kMaxInt64PowerOfTen` is `std::numeric_limits<std::int64_t>::digits10`; `lift_imaginary` asks `double_holds(*i)`; `big_in_range` takes the leading power its caller computed; `power_of_ten` (a forwarder) is inlined; `read_clamped_exponent` returns false on `invalid_argument` alone (`ptr != end` never decides for a token); `value.hpp`'s `mantissa_to_last_nonzero` is the step `significant_digits` and `mantissa_digits` share; `<utility>` dropped; comments say why. Tests: `si` (no tokenize output) becomes `€`; the leading-zero row moves to `0.00000000000000000012345`, which reaches `real_double_or_big`; the 18-digit overflow throw (an ERANGE path row twice) goes; `99999999999999999999` is a row. A second review of the checks (Gemini, and a mutation run of each condition) found two checks no row pinned: the `+` strip in `read_clamped_exponent` (`1.5e+3` reads as `3/2` without it) and `whole != 0` in `read_dotted_decimal` (`0.0000000000000000001e5` reads as the double `1e-14` instead of `1/100000000000000`, as on master); both are rows, each red with its check removed.

Run: `make native-build && make native-test` and the five literal e2e files
Expected: all pass, no build warning.

- [ ] **Step 4: The eval layer against master**

Run, one after another, on Release builds of master (`master-wt`) and of the branch: `make py-benchmark` limited with `-k` to `test_calc_eval_benchmark`, `test_calc_pipeline_benchmark` and the `Iterated Sum Literal Eval` group.
Expected: no group slower than master beyond the control group's drift; a slower one is reported, not tuned.

- [ ] **Step 5: Promotion by digit count**

Run `scripts/native_probe literal` on master and on the branch over: `123456789012345`, `1234567890123456`, `12345678901234567`, `0.1234567890123456`, `0.12345678901234567`, `0.123456789012345678`, `30000000000000004e-17`, `300000000000000041e-18`, `0.00000000000000012345`, `1.00000000000000000000`, `0.1000000000000000055511151231257827021181583404541015625`, `18446744073709551616`, `18446744073709551616.0`.
Expected: every arm as on master. An arm that differs is listed with whether a double or a `Rational` holds the literal; where the branch promotes and master does not, the expression `x·2` with that literal is timed on both with `scripts/native_probe eval`. Record the tables in the findings, then restore the Debug build.

