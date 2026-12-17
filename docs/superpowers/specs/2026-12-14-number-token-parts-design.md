# Prototype: direct `<charconv>` literal reading without a parser layer

Draft, 2026-12-15, branch `refactor/number-token-parts`. No issue and no milestone yet; prototype spike to measure and evaluate the literal layer before committing to a wider `eval` change. History and baseline measurements are in [literal-reading.md](../findings/literal-reading.md).

## Intent and constraints

1. `tokenize` and `NumberToken` do not change: `tcalc::parser::tokenize` runs on every keystroke and emits `Token{ .kind = TokenKind::Number, .data = NumberToken{ .value = "..." } }` with raw text only.
2. No extra parser layer or intermediate token-parts struct (`DecimalParts`, `LiteralParts`) in `src/native/lib/eval/literal.cpp`.
3. `tcalc::eval::literal_value(std::string_view text)` converts the slice directly with C++ `<charconv>` (`std::from_chars` on `std::uint64_t` and `long long`) without copying into `std::string`, without `boost::multiprecision::cpp_int` and without `std::stoll` exceptions. A literal that is no exact `Rational` is read as a double with `std::strtod` on a `std::string` copy: libc++ has `from_chars` for `double` only from LLVM 20, which macOS may lack (2026-12-16, [literal-one-pass-vs-master.md](../findings/literal-one-pass-vs-master.md)).
4. Existing type assignment and promotion semantics stay unchanged (`123` -> `Int64`, `0.5` and `2.5e3` -> `Rational`, `1e16` and `5e-324` -> `double`, `1e400` and `1e-400` and `0.1234567890123456789012` -> `BigReal`, `3i` -> `Complex`, `1e400i` and `(2^53+1)i` -> `BigComplex`, exponents past `BigReal::max_exponent10` -> `Undefined`).
5. Imaginary promotion (`Complex` vs `BigComplex` for `BigReal` or `past_exact_int`) reuses `calc_detail::big_complex`, `past_exact_int`, `to_big` and `to_double` directly, and `tcalc::detail::significant_digits` (`src/native/lib/value.hpp`) is widened to `std::string_view` (zero substring allocation, matching both `e` and `E`) instead of duplicating digit counting in `literal.cpp`.

## Why the previous designs were wrong

### Old `master` (`DecimalParts` + `cpp_int` + `stoll` + `strtod`)

Before `ecc9390`, the evaluator lived in Python and read `NumberToken.value` with `int(s)`, `Decimal(s).as_integer_ratio()` and `float(s)`. `ecc9390` ported that Python reader one-to-one into C++ inside `literal.cpp`:

- Every call copied `std::string_view` into a heap/stack `std::string`, tried leading-`i` string rotation (unreachable from `tokenize`), and scanned for `.`, `e` and `E` multiple times.
- Integers past `int64` (`12345678901234567890`) threw and caught `std::out_of_range` from `std::stoll` twice on the same call (once in `literal_value`, once in `parse_real`).
- Dotted decimals (`0.5`, `3.14159`, `2.5e3`) ran `parse_decimal_parts`, allocating four `std::string` objects character by character, parsing the digits again into `boost::multiprecision::cpp_int`, and multiplying a `cpp_int` by $10$ in a `pow10` loop just to check `int64` bounds.
- Floating-point literals (`1e16`, `1e-400`, `0.5i`) called locale-aware `std::strtod`, then rescanned the mantissa in `literal_digits_are_zero` to distinguish `0e500` from an underflowed `1e-400`, then called `parse_decimal_parts` again on out-of-range exponents (#333), and allocated two substrings in `significant_digits`.

### First branch attempt (`LiteralParts` + `read_parts`)

The uncommitted `LiteralParts` attempt replaced `DecimalParts` with another 12-field grammar struct (`LiteralParts`) and `read_parts(const std::string &)`, forcing `literal_value` to take `const std::string &` for `std::strtod`:

- It still ran an upfront grammar decomposition (`whole`, `.`, `fraction`, `e`/`E`, `exponent`) on every input, then threw those fields away on `1e16`, `1e-3`, `0.5i` and `1.5e-5i` and parsed the string a second time with `std::strtod`.
- Replacing `significant_digits` with `whole_digits.size() + fraction_digits.size() > 15` regressed trailing-zero and leading-zero reals (`0.1000000000000000000`, `1.000000000000000000000`) by constructing two `BigReal` values on inputs a `double` already holds.

## Approaches weighed

1. **Split scientific notation in `tokenize` (`N(1), C(e), N(16)` or `Op(Pow10)`):** Rejected. `C(e)` is Euler's constant ($2.71828\dots$), turning `1e16` into $1 \cdot e \cdot 16$. Even with `OpId::Pow10` (`⏨`), operator precedence changes (`1 / 2e5` becomes $(1 / 2) \cdot 10^5 = 50000$ instead of $5 \cdot 10^{-6}$; `1e16!` and `2e3²` regroup), and `tokens_to_text` in the live editor rewrites user input mid-typing.
2. **Store only a C++ numeric type or full `tcalc::Value` in `NumberToken` at `tokenize` time:** Rejected. A 50-digit literal or `1e400` loses precision if narrowed to `double` or `int64` before `eval`; dropping the raw string breaks live decimal typing (`0.0` rewritten to `0` by `tokens_to_text`), fallback symbol tokens (`∑`, `,`), and `history.dat` pickling; storing `tcalc::Value` (~144+ bytes) bloats every `Token` ~3.5x and pays conversion on every keystroke.
3. **Hybrid `NumberToken` (`std::string value` plus pre-accumulated `{int64 mantissa, int32 exp10, flags}` from `scan_number`):** Deferred. Saves the ~20 to 40 ns `<charconv>` pass on numbers up to 18 digits, at the cost of widening every `Token` by ~16 to 24 bytes and duplicating state across direct `NumberToken{str}` constructors (`bind_parser.cpp` pickle, `token_factories.hpp`, fallback glyphs).
4. **Approach 1 (chosen for this prototype): `NumberToken` keeps `std::string value` only; `literal_value(std::string_view)` converts directly via `<charconv>` (`std::from_chars` for `uint64_t` and `long long`; `std::strtod` for the double read since 2026-12-16) + `__int128` table lookup + shared `eval` promotion.** Zero parser struct, zero string copy on fast paths, zero `Token` bloat. Can later be paired with `eval`-level constant hoisting in `iterate` (Approach 3) if brute-loop gains are wanted.

## Design (Approach 1)

### Signature and shared helper

- `src/native/lib/eval/pub/literal.hpp`: `Value literal_value(std::string_view text);` (header doc updated to state that it reads single number tokens emitted by `tokenize`, such as `"123"`, `"2.5e3"` or `"3i"`).
- `src/native/lib/value.hpp`: `inline int significant_digits(std::string_view text)` slices with `std::string_view` (`find_first_of("eE")` and `find_last_not_of("0.")`), removing its two `std::string` allocations and serving `value.hpp`, `exact.cpp` and `literal.cpp` from one definition.
- Imaginary literal construction inside `literal.cpp` uses existing `calc_detail::big_complex` (`src/native/lib/calc/internal/helpers.hpp`), `past_exact_int`, `to_big` and `to_double` (`src/native/lib/value.hpp`).

### Direct conversion flow in `literal_value(std::string_view text)`

1. **Imaginary suffix peel:** If `!text.empty() && text.back() == 'i'`, set `imaginary = true` and `text.remove_suffix(1)`. No token is empty or a bare `i` (`i` alone is no number token), so there is no empty-text branch.
2. **Direct integer conversion (`std::from_chars` -> `std::uint64_t whole`):**
   Run `std::from_chars(first, last, whole)` into an unsigned `std::uint64_t` (accepts ASCII digits only, never a leading `'-'`), fitting `int64` when `ec == std::errc{} && whole <= kInt64Max`.
   - If `ptr == last && whole_fits`: plain integer (`"123"`, `"007"`). Return `Value{static_cast<std::int64_t>(whole)}` (or lifted imaginary).
   - If `ptr == last && ec != std::errc::invalid_argument`: plain integer past `int64` (`"12345678901234567890"`). Return `Value{BigReal(std::string(text))}` (or lifted to `BigComplex`).
3. **Decimal reading, then the exact `Rational` and the short double (2026-12-16):** When the whole fits `int64`, `literal_value` reads the literal as `Decimal{coeff, power}`, the literal as `coeff * 10^power`, by its shape, decided once: after a dot, `read_dotted_decimal(whole, after_dot)` reads the fraction digits with `std::from_chars` into `std::uint64_t`, then an optional `e`/`E` exponent, skipping `'+'`, with `std::from_chars` into `long long`, clamped to $\pm kExponentClamp$, and returns it when the fraction fits `int64`, `frac_len <= 18` beside a non-zero whole (`coeff = whole * kInt64PowersOfTen[frac_len] + fraction` in `__int128`), and `coeff` fits `int64`, with `power = exp - frac_len`; without a dot, the exponent alone is read and `Decimal{whole, exp}` is the literal. Anything else (`"€"`, `"si"`, a whole or fraction past `int64`) has no `Decimal` and goes to step 4.
   - **Exact `Rational`** (`!imaginary && rest.starts_with('.')`, unchanged from the one-pass reader): when `power` is in `[-18, 18]` and the scaled numerator fits `int64`, return `Value{Rational(num, den)}` (`"."` is `Rational(0)`). A literal without a dot (`1e5`) stays a double, as on master.
   - **Short double (Clinger's fast path):** when `coeff < 10^15` and `|power| <= 22`, return `coeff * 10^power` (or `coeff / 10^-power`) in `double`, lifted when imaginary. Both operands are exact doubles ($10^{22}$ is the largest power of ten a double holds), so the one operation rounds correctly and gives the bits `strtod` gives; below $10^{15}$ the literal has at most 15 significant digits, so the precision escape of step 4 never applies, and the result is never subnormal or out of range. Covers `1e16`, `1e5`, `1e-3`, `0.5i`, `1.5e-5i`; `3.14159e-20` (`power` -25) and subnormals go to step 4. Measured before it (`strtod`, Release, ns): `1e16` 51, `1e-3` 87, `0.5i` 84, against 28, 29, 29 with `from_chars` ([literal-one-pass-vs-master.md](../findings/literal-one-pass-vs-master.md)).
4. **Floating-point conversion (`std::strtod` -> `double d`):**
   Run `std::strtod` on a `std::string` copy of the text, `errno` cleared before it for what step 3 leaves (`3.14159e-20`, `5e-324`, `9.9e18`, `1e400`, `1e-400`, `0.1234567890123456789012`, and non-numeric fallback tokens like `€`).
   - **Unparsed text (`strtod` stops before the end):** Not a valid number (`"€"`, `"si"`). Construct `BigReal(std::string(text))` so Boost throws its existing runtime error, which the app shows as `Invalid inputs`, preserving current behavior.
   - **Range escape (`errno == ERANGE` with a result of `0.0` or infinity):** `strtod` sets `ERANGE` on overflow (`1e400`, or a 401-digit decimal `100...0.0`), on non-zero underflow to `0.0` (`1e-324`, `1e-400`), and on a subnormal (`5e-324`), which stays for the precision escape below; a true zero (`0e99999999999999999999`, `0.0e-99999999999999999999`) sets nothing, so the leading power below always has a non-zero digit. Compute the leading base-10 power directly from the `string_view` (first non-zero mantissa digit offset relative to `.` plus clamped exponent, zero allocation):
     - Above `BigReal::max_exponent10` ($2^{58}$): throw `CalculatorError(std::string(errmsg::kUndefined), ErrorKind::Invalid)` (#333).
     - Below `BigReal::min_exponent10`: return `Value{0.0}` (or `Complex(0.0, 0.0)`).
     - Otherwise return `Value{BigReal(std::string(text))}` (or lifted to `BigComplex`).
   - **Precision escape (subnormal or >15 significant mantissa digits):** When `std::fpclassify(d) == FP_SUBNORMAL` or `tcalc::detail::significant_digits(text)` (zero allocation, handles both `e` and `E`) exceeds `std::numeric_limits<double>::digits10` ($15$), ask whether the literal is the same number as `detail::shortest_decimal(d)`, the double's shortest decimal: the same significant digits (the mantissa without its dot and the zeros around them, compared in place with `std::ranges::equal`) and the same leading power (`leading_power`); promote to `Value{BigReal(text)}` if not. Since 2026-12-17 this replaces `BigReal exact{text} != to_big(d)`, two `BigReal` parses that a literal staying a double paid for nothing ([literal-one-pass-vs-master.md](../findings/literal-one-pass-vs-master.md)). One literal changes arm: past about 80 digits `BigReal` itself drops the far digits, so `0.1` followed by 80 zeros and a `1` compared equal and stayed `double 0.1`; read in place it is a `BigReal`. Trailing-zero normals like `0.1000000000000000000` and `1.000000000000000000000` count 1 significant digit and never allocate a `BigReal`; representable subnormals like `5e-324` and `1e-320` read as their shortest decimal and stay `double`; lossy subnormals like `1.2345678901234E-320` and `1.2345678901234e-320` promote to `BigReal`.
   - Otherwise return `Value{d}` (or lifted imaginary).

## Expected gain and known limits (review baseline)

- **What changes structurally:** `literal.cpp` drops all string-building loops, `DecimalParts`, `LiteralParts`, `cpp_int`, `pow10`, `stoll` exception paths, `literal_digits_are_zero`, and allocating `significant_digits` substrings. Every arm is reached in 1 `<charconv>` call (`int64`), 1 `strtod` call on a copy (`1e16`, `0.5i`), or 2 to 3 bounded `<charconv>` calls on slices (`Rational` decimals).
- **Per-literal speedup:** ~35% to 55% faster per `literal_value` call (`Rational` ~100-170 ns down to ~55-110 ns bounded by `boost::rational`'s `std::gcd`; scientific `double` like `1e16` or `0.5i` ~75-115 ns down to ~30-45 ns by replacing `strtod` + scans with single-pass `from_chars(double)`). Since the double read went back to `strtod` (2026-12-16), `1e16` reads in `52 ns` against `29 ns` with `from_chars` ([literal-one-pass-vs-master.md](../findings/literal-one-pass-vs-master.md)).
- **End-to-end ceiling (why Approach 1 alone will not transform whole-expression benchmarks):**
  - Single scalar expressions (`Calc Eval`) read 2 to 15 literals, so saving 40 to 60 ns per literal saves <1 µs total (invisible next to pybind11 dispatch, `shunting_yard` allocations and math kernels).
  - Scalar collections (`Collection E2E [scalar]` and `Collection Aggregation HOT`, 10,000 to 25,000 decimal literals) save ~0.4 to 1.0 ms per evaluation.
  - Iterated brute-force sums (`Iterated Sum Literal`, 20,000 steps) spend 88% to 95% of their time re-running `shunting_yard` on nested parens/powers and running `WideRational` (`int256_t` GCD) + overflow-retry math kernels; literal reading is only 5% to 11% of the loop, capping Approach 1's end-to-end loop gain at ~2% to 4%. Large brute-loop speedups require Approach 3 (hoisting constant literals and sub-RPNs out of `iterate`).

## Verification and measurements

1. **Correctness:** `make native-test` (`test_eval.cpp` literal and RPN rows) and the six real-module Python e2e suites (`test_eval_e2e.py`, `test_reductions_e2e.py`, `test_collection_bindings.py`, `ui/test_format_result_e2e.py`, `ui/test_controller_status.py`, `ui/test_history.py`), one pytest process per file. Note: a 401-digit dotted decimal with no `e` (`1` followed by 400 `'0'`s and `.0`, #346) now promotes to `BigReal` instead of `float inf` because the double read's range error is checked regardless of `has_e` (`from_chars`'s `result_out_of_range`, and `strtod`'s `ERANGE` with an infinite result since 2026-12-16).
2. **Measurements (Release build):**
   - Microbenchmark: `scripts/native_probe literal --time 1000000` on `123`, `0.5`, `3.14159`, `1.5e-5`, `2.5e3`, `1e5`, `1e-3`, `5e-324`, `1e400`, `0.5i`, `1.5e-5i`, `0.1000000000000000000`, `0.1234567890123456789012`.
   - Collection e2e & hot aggregation: `tests/benchmark/perf/test_collection_pipeline.py` (`test_collection_e2e_scalar` and `test_collection_aggregation_hot` on `decimal` and `int`), with `test_tokenize_collection_scalar` kept as the unchanged control group.
   - Iterated brute loop: `tests/benchmark/perf/test_iterated_pipeline.py` (`Iterated Sum Literal Eval`), keeping `Iterated Sum Literal Tokenize` in the table as the mandatory noise control.
   - Record all numbers, including the control group's drift, in a single indexed findings file (`docs/superpowers/findings/literal-reading.md`).
