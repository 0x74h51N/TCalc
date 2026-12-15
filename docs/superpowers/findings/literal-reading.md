# Literal reading

## Where a number literal is read, and why there (2026-12-14, master ec38dc6)

- `scan_number` (`parser/parser.cpp`) walks a literal's digits, its `.`, its `e` or `E`, the exponent's sign and digits, and keeps only the text in `NumberToken.value`. `docs/parser.md` says the same: "parsed to a value later, by native `literal_value`".
- The reader came from the Python evaluator. Before `ecc9390` (refactor/native: eval p-2) the tokenizer was native and the evaluator Python, so a number crossed the binding as text and `parse_number_token` (`src/tcalc/core/utils.py` at `ecc9390^`) read it with `Decimal(s)` and `as_integer_ratio()`. `ecc9390` ported it to C++ one to one (`parse_decimal_parts`: "split the way Decimal does"); it was not moved into the tokenizer. No spec, plan or finding records a reason to keep it in the evaluator.
- After tokenize the text is scanned again by: `literal_value` (a copy of the text, the imaginary unit's rotation, `find('.')`, a `stoll` attempt), `exact_decimal` (`parse_decimal_parts` builds four strings, then a `cpp_int` coefficient and a `cpp_int` power of ten in a loop), `parse_real` (`find('.')`, `find('e')`, `find('E')`, `strtod`, `literal_digits_are_zero`, `significant_digits` with two substrings, `BigReal(text)`), and in `eval/exact.cpp` `short_number` (size and `find_first_of("eE")`), `log_of_base` (`== "10"`) and `held_literal` (`significant_digits`).
- Unreachable from tokens: the sign in `parse_decimal_parts` (`scan_number` starts at a digit or a `.`, and a minus is an Op token) and the leading imaginary unit in `literal_value` (`i3` tokenizes as the constant `i` and `3`). Only direct calls (`native_probe literal`, the `literal_value` rows of `test_eval.cpp`) reach them.
- `NumberToken` also holds text that is no number (#347): a unicode op symbol used as a label (`parser.cpp:559`), any other codepoint (`parser.cpp:327`). `scripts/native_probe eval "2€"` tokenizes to `2` and `€`, and the evaluator lets Boost's `RuntimeError: Can not construct a floating point with non-numeric content` out, not a `CalculatorError` (`scripts/probe eval` shows the same). The app shows it as `Invalid inputs` through `controller.py`'s `except Exception`.

## What reading costs (2026-12-14, Release, master ec38dc6)

`native_probe literal --time 200000`, median ns:

| Literal | Type | ns |
|---|---|---|
| 2, 3, 4 | int | 30 |
| 0.5, 1.5, 2.5 | Rational | 91 to 95 |
| 0.25 | Rational | 100 |
| 3.14159 | Rational | 163 |
| 2.71828 | Rational | 160 |
| 1.5e-5 | Rational | 132 |
| 2.5e3 | Rational | 113 |
| 1e5 | float | 71 |
| 1e-3 | float | 113 |
| 1e400 | BigReal | 118 |
| 0.1234567890123456789012 | BigReal | 917 |

The brute loop walks its body's RPN every step (`iterate`, `eval/eval.cpp`), so every literal in the body is read again every step. `tests/benchmark/perf/test_iterated_pipeline.py`, groups `Iterated Sum Literal Tokenize` and `Iterated Sum Literal Eval` (`ITERATED_LITERAL_EXPRESSIONS`, $20000$ steps, closed forms off), Release module, median ms; the read share is the literal costs above times $20000$ over the eval time:

| Tier | Body | Tokenize | Eval | Literal reads per step | Read share |
|---|---|---|---|---|---|
| simple | 0.5n | 0.0018 | 18.6 | 91 ns | 9.8 % |
| medium | (0.5n^{2}+1.5n) | 0.0024 | 48.5 | 216 ns | 8.9 % |
| complex | ((2.5n+1.5)^{3}+0.25n) | 0.0028 | 65.2 | 320 ns | 9.8 % |
| heavy | (3.14159n+1.5e-5)^{4}(2.71828n-2.5e3)^{4} | 0.0033 | 237 | 628 ns | 5.3 % |
| sick | ((3.14159n+1.5e-5)^{4}(2.71828n-0.1234567890123456789012)^{4})^{2} | 0.0036 | 239 | 1462 ns | 12.2 % |

- Tokenize is about $10^{-4}$ of the eval time in these loops; the reads are there.
- A single expression (`Calc Pipeline`, `Tokenize` and `Calc Eval` groups): tokenize 0.0013 to 0.017 ms, eval 0.0011 to 0.34 ms. On `simple` (`2 + 3`) tokenize (1.3 µs) is more than eval (1.1 µs).
- The read share is the ceiling of what a reader without the scan can save; building the value still costs something, not measured.
- Commands: `scripts/native_probe literal --time 200000 0.5 3.14159`; `PYTHONPATH=src python -m pytest tests/benchmark/perf/test_iterated_pipeline.py -k literal --benchmark-columns=median` on a Release module (`make native-build NATIVE_BUILD_TYPE=Release`).

## Code that does a literal reader's job elsewhere (2026-12-14, branch refactor/number-token-parts at 5d09a31)

- The double range rule (#345). `parse_real` keeps the double when it is finite and not a zero out of nonzero digits (`float_ok`). `apply` judges a double result by `outside_double_range` and `escaped_double_range` (`eval/eval.cpp`): infinity, a zero out of nonzero operands, or the subnormal band. The literal's copy has no subnormal band, and a subnormal literal sheds digits: `scripts/native_probe eval '1.2345e-320' '1.2345e-160·1e-160'` gives `float 1.2347e-320` for the literal and `BigReal 1.2345e-320` for the product. Up to 15 digits it is a double; past 15 the `significant_digits` check makes it a BigReal (`1.2345678901234567e-310`). No issue reports it (`gh issue list --state all --search "subnormal in:body,comments"`).
- The Rational fit. `exact_decimal` checks a `cpp_int` numerator and denominator against int64's bounds; `narrow(WideRational)` (`calc/internal/helpers.hpp`) does the same on `int256_t`. Exact int64 products elsewhere use `__int128` (`calc/statistic.cpp`, `calc/arithmetic.cpp`).
- The power of ten. `pow10` in `literal.cpp` multiplies a `cpp_int` in a loop; `whole_of` (`calc/number_theory.cpp`) takes `mp::pow(BigInt(kDecimalBase), n)`. No int64 table of powers of ten exists.
- The split into digits and an exponent. `whole_of` splits BigReal's own scientific text (`str`, `stoll` on the exponent, dot and trailing zeros dropped); its input is Boost's output, not a literal.
- The imaginary wrap. `literal_value` lifts its real part with `past_exact_int`, `to_big` and `BigComplexComponent` from `value.hpp`, the lifts `apply` uses.
- Other readers of a `NumberToken`'s text, all in `eval/exact.cpp`: `short_number` (size and `find_first_of("eE")`, called by `plain_operand` on every call's argument row, so every step of a loop over a call), `long_literal`, `log_of_base` (`== "10"`), `held_literal` (`significant_digits`).
- Which type a literal gets follows its spelling, not its value: `1e5` and `1E5` are `float 100000.0`, `1.0e5` is `Rational 100000/1`; an imaginary literal never takes the Rational path (`0.5i` is `complex 0.5j`). `scripts/native_probe literal 1e5 1.0e5 0.5i`.
- A decimal with no exponent is never range checked (#346): `parse_real` runs `float_ok` only when the literal has an `e`. A 401-digit integer with `.5` is a BigReal (its 402 digits pass `significant_digits`), the same digits with `.0` are `float inf` (`significant_digits` drops the trailing `.0` and counts 1), and the same digits with no dot are `BigReal 1e+400`. `big="1$(printf '0%.0s' {1..400})"; scripts/native_probe literal "$big.0" "$big"`.
- `significant_digits` counts the mantissa's digits up to its last nonzero one, leading zeros included (`0.0000000000000001234` counts 19). Past 15 the reader builds `BigReal(text)` and keeps it only when the double's shortest decimal (`to_big(double)`) differs; a literal of at most 15 significant digits always equals it, so the leading zeros only cost the build, except in the subnormal band, where the double's shortest decimal differs and the count decides between `float` and `BigReal`.

## The `LiteralParts` first attempt audited (2026-12-15, branch refactor/number-token-parts over 5d09a31)

- An initial uncommitted attempt (`LiteralParts` + `read_parts(const std::string &)`) replaced `DecimalParts` with a 12-field grammar struct that eagerly ran up to three `std::from_chars` calls on every number and still called `std::strtod` on `double` paths (`1e5`, `0.5i`, `1.5e-5i`) while regressing trailing-zero `double` literals (`0.1000000000000000000`) by dropping `significant_digits`.
- Microbenchmark (`scripts/native_probe literal --time 1000000`, Release): `0.5` 99 to 63 ns, `2.5e3` 119 to 60 ns, `1.5e-5` 140 to 79 ns, `3.14159` 169 to 113 ns, `123` 32 to 25 ns, `1e5` 73 to 59 ns, `0.5i` 103 to 84 ns, `0.1234567890123456789012` 962 to 685 ns. Note that `frame.hpp`'s `median_ns` calls `steady_clock::now()` around each individual call (~19 ns vDSO clock overhead included in both sides, so `Diff ns` is exact while `Diff %` is compressed toward zero).
- Audit of the sequential `Iterated Sum Literal` runs (`origin/master` `133f4b2` vs `LiteralParts`): the reported `-4.05 ms` (`-8.3%`) on `medium` exceeded the total physical saving `literal_value` can produce over $20000$ steps ($20000 \cdot 80\text{ ns} = 1.60\text{ ms}$, `3.3%`), and on `heavy` (`rounds=10`, physical saving $20000 \cdot 246\text{ ns} = 4.92\text{ ms}$, `2.1%`) `Iterated Sum Literal Eval` reported `-12.21 ms` (`-5.2%`) while `Iterated Sum Literal` (identical loop plus one `0.0033 ms` `tokenize`) reported `+1.75 ms` (`+0.7%`), showing a ~14 ms (`6%`) sequential run drift when the `Tokenize` control group was omitted.
- Single-expression scalar collections (`tests/benchmark/perf/test_collection_pipeline.py`, `Collection E2E [scalar]` and `Collection Aggregation HOT` on $10000$ to $25000$ decimal literals) skip `shunting_yard` (`eval.cpp:986`) and arithmetic, making them the existing e2e benchmark where `literal_value` is not masked by `WideRational` or `1e16!`.

## Direct `<charconv>` reader measured (2026-12-15, Release, branch refactor/number-token-parts over 5d09a31)

Side-by-side Release builds comparing restored `HEAD` (`5d09a31`, original `DecimalParts` / `cpp_int` / `stoll` / `strtod` reader) against Approach 1 (`std::from_chars` on `uint64_t` / `long long` / `double` + `__int128` `kPowersOfTen` + zero-allocation `significant_digits(std::string_view)`). Each value is the median.

### Microbenchmark (`native_probe literal --time 1000000`)

Command: `native_probe literal 123 0.5 3.14159 1.5e-5 2.5e3 1e5 1e-3 5e-324 1e400 0.5i 1.5e-5i 0.1000000000000000000 0.1234567890123456789012 --time 1000000` (includes ~19 ns per-call `steady_clock::now()` overhead on both sides).

| Literal | Type | `5d09a31` ns | Approach 1 ns | Diff ns | Diff % |
|---|---|---|---|---|---|
| 123 | int | 32 | 18 | -14 | -43.8 |
| 0.5 | Rational | 98 | 46 | -52 | -53.1 |
| 3.14159 | Rational | 165 | 92 | -73 | -44.2 |
| 1.5e-5 | Rational | 139 | 61 | -78 | -56.1 |
| 2.5e3 | Rational | 114 | 26 | -88 | -77.2 |
| 1e5 | float | 72 | 27 | -45 | -62.5 |
| 1e-3 | float | 115 | 28 | -87 | -75.7 |
| 5e-324 | float | 229 | 31 | -198 | -86.5 |
| 1e400 | BigReal | 150 | 103 | -47 | -31.3 |
| 0.5i | complex | 101 | 29 | -72 | -71.3 |
| 1.5e-5i | complex | 134 | 32 | -102 | -76.1 |
| 0.1000000000000000000 | float | 321 | 58 | -263 | -81.9 |
| 0.1234567890123456789012 | BigReal | 943 | 599 | -344 | -36.5 |

### Collection pipeline (`test_collection_pipeline.py`)

Command: `.venv/bin/python -m pytest tests/benchmark/perf/test_collection_pipeline.py -k "test_tokenize_collection_scalar or test_collection_e2e_scalar or (test_collection_aggregation_hot and mean and (decimal or int))" -q`

| Group / Case | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
|---|---|---|---|---|
| `Tokenize-W-Collection [scalar]` (control) simple | 0.0015 | 0.0015 | +0.0001 | +4.1 |
| `Tokenize-W-Collection [scalar]` (control) medium | 0.0063 | 0.0065 | +0.0002 | +3.8 |
| `Tokenize-W-Collection [scalar]` (control) complex | 0.0538 | 0.0565 | +0.0027 | +5.1 |
| `Tokenize-W-Collection [scalar]` (control) heavy | 0.5515 | 0.5859 | +0.0344 | +6.2 |
| `Tokenize-W-Collection [scalar]` (control) sick | 1.4104 | 1.4970 | +0.0867 | +6.1 |
| `Collection E2E [scalar]` simple ($10$ items) | 0.0034 | 0.0028 | -0.0006 | -18.5 |
| `Collection E2E [scalar]` medium ($100$ items) | 0.0206 | 0.0143 | -0.0063 | -30.7 |
| `Collection E2E [scalar]` complex ($1000$ items) | 0.1923 | 0.1284 | -0.0639 | -33.2 |
| `Collection E2E [scalar]` heavy ($10000$ items) | 1.9889 | 1.2969 | -0.6920 | -34.8 |
| `Collection E2E [scalar]` sick ($25000$ items) | 5.1616 | 3.4339 | -1.7277 | -33.5 |
| `Collection Aggregation HOT` `mean` simple-decimal ($10$) | 0.0146 | 0.0151 | +0.0005 | +3.4 |
| `Collection Aggregation HOT` `mean` simple-int ($10$) | 0.0067 | 0.0054 | -0.0013 | -19.2 |
| `Collection Aggregation HOT` `mean` medium-decimal ($100$) | 0.1386 | 0.0717 | -0.0669 | -48.3 |
| `Collection Aggregation HOT` `mean` medium-int ($100$) | 0.0609 | 0.0478 | -0.0131 | -21.6 |
| `Collection Aggregation HOT` `mean` complex-decimal ($1000$) | 1.4280 | 0.7323 | -0.6957 | -48.7 |
| `Collection Aggregation HOT` `mean` complex-int ($1000$) | 0.6318 | 0.4904 | -0.1414 | -22.4 |

Even with the unchanged `Tokenize` control group drifting `+3.8%` to `+6.2%` slower during the second run, Approach 1 cuts `Collection Aggregation HOT` (`complex-mean-decimal`, $1000$ decimal literals) by `-48.7%` and `Collection E2E [scalar]` (`sick`, $25000$ decimal literals including tokenize) by `-33.5%` (`-1.73 ms`).

### Iterated brute loop (`test_iterated_pipeline.py -k literal`)

Command: `.venv/bin/python -m pytest tests/benchmark/perf/test_iterated_pipeline.py -k "literal" -q` ($20000$ steps, closed forms off).

| Group / Case | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
|---|---|---|---|---|
| `Iterated Sum Literal Tokenize` (control) simple | 0.0019 | 0.0018 | -0.0000 | -2.2 |
| `Iterated Sum Literal Tokenize` (control) medium | 0.0022 | 0.0022 | -0.0000 | -1.2 |
| `Iterated Sum Literal Tokenize` (control) complex | 0.0027 | 0.0028 | +0.0000 | +1.3 |
| `Iterated Sum Literal Tokenize` (control) heavy | 0.0033 | 0.0032 | -0.0001 | -2.9 |
| `Iterated Sum Literal Tokenize` (control) sick | 0.0035 | 0.0034 | -0.0001 | -2.9 |
| `Iterated Sum Literal Eval` simple | 19.0463 | 17.9289 | -1.1174 | -5.9 |
| `Iterated Sum Literal Eval` medium | 47.0753 | 44.6843 | -2.3910 | -5.1 |
| `Iterated Sum Literal Eval` complex | 65.5535 | 58.6876 | -6.8659 | -10.5 |
| `Iterated Sum Literal Eval` heavy | 233.6317 | 217.6282 | -16.0034 | -6.8 |
| `Iterated Sum Literal Eval` sick | 232.1346 | 219.3267 | -12.8079 | -5.5 |
| `Iterated Sum Literal` (with tokenize) simple | 18.9647 | 17.3135 | -1.6512 | -8.7 |
| `Iterated Sum Literal` (with tokenize) medium | 47.2548 | 43.0507 | -4.2040 | -8.9 |
| `Iterated Sum Literal` (with tokenize) complex | 64.3501 | 61.2851 | -3.0650 | -4.8 |
| `Iterated Sum Literal` (with tokenize) heavy | 232.2752 | 224.1824 | -8.0928 | -3.5 |
| `Iterated Sum Literal` (with tokenize) sick | 232.2091 | 217.1662 | -15.0429 | -6.5 |

`Iterated Sum Literal Tokenize` stayed within `-2.9%` to `+1.3%`. On `simple` (`-1.12 ms`, theoretical ceiling $20000 \cdot 52\text{ ns} = 1.04\text{ ms}$) and `medium` (`-2.39 ms`, theoretical ceiling $20000 \cdot 118\text{ ns} = 2.36\text{ ms}$), `Iterated Sum Literal Eval` tracks the microbenchmark ceiling closely; `complex` through `sick` still show ~2% to 4% run-to-run variance on `rounds = 10..20` because `WideRational` arithmetic and nested `shunting_yard` allocations dominate the loop.

## Next stage after Approach 1: eval-level loop hoisting and type-cost notes (2026-12-15, for Approach 3 spec)

Recorded here so it is not lost while [the `<charconv>` literal prototype](../specs/2026-12-14-number-token-parts-design.md) (Approach 1) is implemented, measured and reviewed first:

- **Why a fast `literal_value` alone caps at ~2% to 4% on brute loops:** `iterate` (`src/native/lib/eval/eval.cpp:942-971`) shunts only its top-level `body` span once before the `for (std::int64_t m = first; m <= last; ++m)` loop. Inside each of the $20000$ steps:
  1. `walk_rpn` (`eval.cpp:1047-1049`) calls `literal_value` again on every `TokenKind::Number` in the RPN, paying string conversion and `boost::rational`'s `std::gcd` $20000$ times on constants that never depend on the loop variable.
  2. Every nested `ParenToken` and `LatexToken` (`(0.5n^{2}+1.5n)`, `^{4}`) calls `eval_row` (`eval.cpp:1278`) -> `shunting_yard` -> `normalize`, allocating fresh `std::vector<Token>` buffers on every iteration ($6$ shunts per step $\times 20000 = 120000$ vector allocations on `heavy`).
- **Approach 3 scope (separate spec and plan after Approach 1):** Prepare an evaluated/pre-shunted RPN representation once per `iterate` (or `eval_row` preparation) so constant `TokenKind::Number` operands convert to `tcalc::Value` once before the loop and nested `ParenToken` / `LatexToken` sub-rows shunt once before the loop, cutting the loop's literal-reading and RPN-building cost by ~99.995% instead of ~40%.
- **Type-assignment cost in iterated scientific/decimal expressions:** Because `1e5` and `15e-6` (no dot) become `double` while `2.5e3`, `1.5e-5` and `3.14159` (with dot) become `Rational`, evaluating `(3.14159n+1.5e-5)^{4}(2.71828n-2.5e3)^{4}` runs 256-bit `WideRational` (`int256_t`) products/sums + `int256_t` `gcd` + `try_rational_pow` overflow checks + `double` fallback retries at ~11.8 µs/step (`237 ms` for $20000$ steps) compared with ~15 ns/step (`0.3 ms`) in IEEE-754 `double`. Keep this separation visible when designing Approach 3 so constant-hoisting gains are not confused with `WideRational` arithmetic cost.
