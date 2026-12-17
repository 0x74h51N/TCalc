# Literal one-pass reader: measurements

The `<charconv>` reader of `literal_value` (Approach 1, [spec](../specs/2026-12-14-number-token-parts-design.md)) on branch `refactor/number-token-parts`, measured against the commit before it and against master.

## Against `5d09a31` (2026-12-15)

Release build (`-O3`), measured sequentially under controlled CPU conditions against restored `HEAD` (`5d09a31`, before Approach 1) on branch `refactor/number-token-parts`.

### Iterated Sum Literal Eval

| Case    | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms  | Diff % |
| ------- | ------ | ------------ | ------------- | -------- | ------ |
| simple  | 60     | 19.0463      | 17.9289       | -1.1174  | -5.9   |
| medium  | 40     | 47.0753      | 44.6843       | -2.3910  | -5.1   |
| complex | 20     | 65.5535      | 58.6876       | -6.8659  | -10.5  |
| heavy   | 10     | 233.6317     | 217.6282      | -16.0034 | -6.8   |
| sick    | 10     | 232.1346     | 219.3267      | -12.8079 | -5.5   |

### Iterated Sum Literal

| Case    | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms  | Diff % |
| ------- | ------ | ------------ | ------------- | -------- | ------ |
| simple  | 60     | 18.9647      | 17.3135       | -1.6512  | -8.7   |
| medium  | 40     | 47.2548      | 43.0507       | -4.2040  | -8.9   |
| complex | 20     | 64.3501      | 61.2851       | -3.0650  | -4.8   |
| heavy   | 10     | 232.2752     | 224.1824      | -8.0928  | -3.5   |
| sick    | 10     | 232.2091     | 217.1662      | -15.0429 | -6.5   |

### Iterated Sum Literal Tokenize (control)

| Case    | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
| ------- | ------ | ------------ | ------------- | ------- | ------ |
| simple  | 120    | 0.0019       | 0.0018        | -0.0000 | -2.2   |
| medium  | 120    | 0.0022       | 0.0022        | -0.0000 | -1.2   |
| complex | 120    | 0.0027       | 0.0028        | +0.0000 | +1.3   |
| heavy   | 120    | 0.0033       | 0.0032        | -0.0001 | -2.9   |
| sick    | 120    | 0.0035       | 0.0034        | -0.0001 | -2.9   |

### Collection E2E `[scalar]`

| Case           | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
| -------------- | ------ | ------------ | ------------- | ------- | ------ |
| simple (10)    | 120    | 0.0034       | 0.0028        | -0.0006 | -18.5  |
| medium (100)   | 120    | 0.0206       | 0.0143        | -0.0063 | -30.7  |
| complex (1000) | 120    | 0.1923       | 0.1284        | -0.0639 | -33.2  |
| heavy (10000)  | 10     | 1.9889       | 1.2969        | -0.6920 | -34.8  |
| sick (25000)   | 10     | 5.1616       | 3.4339        | -1.7277 | -33.5  |

### Collection Aggregation HOT

| Case                        | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
| --------------------------- | ------ | ------------ | ------------- | ------- | ------ |
| simple-mean-decimal (10)    | 120    | 0.0146       | 0.0151        | +0.0005 | +3.4   |
| simple-mean-int (10)        | 120    | 0.0067       | 0.0054        | -0.0013 | -19.2  |
| medium-mean-decimal (100)   | 120    | 0.1386       | 0.0717        | -0.0669 | -48.3  |
| medium-mean-int (100)       | 120    | 0.0609       | 0.0478        | -0.0131 | -21.6  |
| complex-mean-decimal (1000) | 120    | 1.4280       | 0.7323        | -0.6957 | -48.7  |
| complex-mean-int (1000)     | 120    | 0.6318       | 0.4904        | -0.1414 | -22.4  |

### Tokenize-W-Collection `[scalar]` (control)

| Case           | Rounds | `5d09a31` ms | Approach 1 ms | Diff ms | Diff % |
| -------------- | ------ | ------------ | ------------- | ------- | ------ |
| simple (10)    | 120    | 0.0015       | 0.0015        | +0.0001 | +4.1   |
| medium (100)   | 120    | 0.0063       | 0.0065        | +0.0002 | +3.8   |
| complex (1000) | 120    | 0.0538       | 0.0565        | +0.0027 | +5.1   |
| heavy (10000)  | 10     | 0.5515       | 0.5859        | +0.0344 | +6.2   |
| sick (25000)   | 10     | 1.4104       | 1.4970        | +0.0867 | +6.1   |

### Literal read alone

Command: `scripts/native_probe literal ... --time 1000000` (Release build, median ns over 1000000 calls of `literal_value`).

| Literal                  | Type     | `5d09a31` ns | Approach 1 ns | Diff ns | Diff % |
| ------------------------ | -------- | ------------ | ------------- | ------- | ------ |
| 123                      | int      | 32           | 18            | -14     | -43.8  |
| 0.5                      | Rational | 98           | 46            | -52     | -53.1  |
| 3.14159                  | Rational | 165          | 92            | -73     | -44.2  |
| 1.5e-5                   | Rational | 139          | 61            | -78     | -56.1  |
| 2.5e3                    | Rational | 114          | 26            | -88     | -77.2  |
| 1e5                      | float    | 72           | 27            | -45     | -62.5  |
| 1e-3                     | float    | 115          | 28            | -87     | -75.7  |
| 5e-324                   | float    | 229          | 31            | -198    | -86.5  |
| 1e400                    | BigReal  | 150          | 103           | -47     | -31.3  |
| 0.5i                     | complex  | 101          | 29            | -72     | -71.3  |
| 1.5e-5i                  | complex  | 134          | 32            | -102    | -76.1  |
| 0.1000000000000000000    | float    | 321          | 58            | -263    | -81.9  |
| 0.1234567890123456789012 | BigReal  | 943          | 599           | -344    | -36.5  |

## The double read back on `strtod` (2026-12-16)

A code review of `refactor/number-token-parts` flagged `std::from_chars(..., double &)` in `real_double_or_big`: libc++ adds the floating-point overloads in LLVM 20, behind an availability macro (`_LIBCPP_INTRODUCED_IN_LLVM_20`, `libcxx/src/include/from_chars_floating_point.h`), and no source names the Xcode release that ships them. CI runs only on Ubuntu, so a macOS build was not tried. On the human agent's decision the double read went back to `strtod` on a `std::string` copy; the integer and dotted `Rational` paths keep `from_chars`.

- `strtod` sets `ERANGE` for a subnormal too, where `from_chars` gave a value: with `errno == ERANGE` alone, `literal_value :: the smallest subnormal double stays a double` and five e2e rows (`mod-subnormal-stays-float`, `reduction-guard-min-subnormal-item`, `reduction-wide-sum-keeps-small-imag`, `reduction-wide-sum-keeps-small-term`, `reduction-wide-sum-keeps-two-small-terms`) went red. The range branch takes `ERANGE` only with a zero or infinite result.
- The locale does not reach it: with `LC_ALL=de_DE.UTF-8`, after a `QApplication` set `LC_NUMERIC` to `de_DE.UTF-8`, master's `strtod` reader and this branch read `3.14159e-20*1`, `0.1234567890123456789012*1` and `2.5e-19*4` the same (`float 3.14159e-20`, `BigReal 0.1234567890123457`, `float 1e-18`); a throwaway script, since the probe frame builds no `QApplication`.

`scripts/native_probe literal 1e16 2.5e18 0.1234567890123456789012 3.14159e-20 1e400 5e-324 --time 1000000`, Release, medians in ns, `from_chars` then `strtod`, same values: `1e16` `29`, `52`; `2.5e18` (`Rational`) `27`, `27`; `0.1234567890123456789012` `623`, `670`; `3.14159e-20` `47`, `117`; `1e400` `101`, `112`; `5e-324` `243`, `420`. The benchmark groups were not run again.

The same review found four branches no token reaches, and they were taken out: the `+-` exponent check (`tokenize` cuts `1e+-3` into `1 e + - 3`), the non-`e` suffix after a fraction (`1.5x3` and `1.5.3` are cut too), `leading_power`'s all-zero return (`0e99999999999999999999` is `float 0.0`, never out of range), and `literal_value`'s empty-text branch (`i` alone is no number token; only the direct `literal_value("")` and `literal_value("i")` calls of `test_eval.cpp` reached it, and they went with it).

## The double read against master, and Clinger's fast path (2026-12-16)

`scripts/native_probe literal 1e16 1e5 1e-3 2.5e18 3.14159e-20 5e-324 1e-320 1e400 1e-400 0.5i 1.5e-5i 0.1234567890123456789012 123 0.5 3.14159 --time 1000000`, Release, medians in ns, run one after another: master (`origin/master` native code), the `from_chars` reader (`b4a2017`), the `strtod` reader (`962044a`), and the `strtod` reader with the fast path (plan Task 4).

| Literal | master | from_chars | strtod | fast path |
|---|---|---|---|---|
| 1e16 | 71 | 28 | 51 | 29 |
| 1e5 | 70 | 27 | 52 | 28 |
| 1e-3 | 110 | 29 | 87 | 29 |
| 0.5i | 95 | 29 | 84 | 23 |
| 1.5e-5i | 127 | 31 | 108 | 29 |
| 3.14159e-20 | 170 | 46 | 115 | 120 |
| 5e-324 | 224 | 236 | 417 | 428 |
| 1e-320 | 214 | 193 | 365 | 381 |
| 1e400 | 143 | 98 | 104 | 115 |
| 1e-400 | 144 | 100 | 104 | 114 |
| 0.1234567890123456789012 | 892 | 613 | 677 | 677 |
| 2.5e18 | 141 | 27 | 26 | 27 |
| 123 | 30 | 17 | 17 | 18 |
| 0.5 | 91 | 43 | 46 | 44 |
| 3.14159 | 158 | 89 | 91 | 90 |

- The `strtod` reader is faster than master on every double but the subnormals; on `5e-324` and `1e-320` glibc's `strtod` takes about 180 ns more than `from_chars`, so they read slower than on master.
- Floating-point `from_chars` in libc++ carries `_LIBCPP_AVAILABILITY_FROM_CHARS_FLOATING_POINT`, which on Apple is `_LIBCPP_INTRODUCED_IN_LLVM_20`: a macOS 26.0 deployment target (`libcxx/include/__configuration/availability.h`, main). libc++ defines no `__cpp_lib_to_chars`, so no feature-test macro tells the two apart.
- The fast path (spec step 3): a literal that reads as `coeff * 10^power` with `coeff < 10^15` and `|power| <= 22` is one multiply or divide of two exact doubles, which rounds as `strtod` does. It brings `1e16`, `1e5`, `1e-3`, `0.5i` and `1.5e-5i` to the `from_chars` times. What it leaves to `strtod` (`3.14159e-20`, subnormals, past a double's range) pays the decimal read before it, 5 to 16 ns in this run. The `Rational` and integer rows do not change; the iterated benchmark bodies read `Rational` literals, so their groups were not run again.

The human agent saw the code quality of the fast-path commit drop, with two of its problems: the fraction read on a literal without a dot, and the nested flow of `literal_value`; a Gemini review they asked for (2026-12-17) confirmed both and named two more, the table names and the limit's comment. After it, `literal_value` tells a dotted literal from an exponent-only one once and reads only the fraction after a dot (`read_dotted_decimal`); the tables are named by type. The same command, Release, fast path then the reviewed code, same types: `1e16` `29`, `26`; `1e-3` `29`, `27`; `0.5i` `23`, `24`; `3.14159e-20` `120`, `127`; `5e-324` `428`, `440`; `0.5` `44`, `46`; within the drift of one run.

## The precision escape without BigReal (2026-12-17)

`BigReal exact{text} != to_big(d)` parsed two `BigReal`s (the literal, and `shortest_decimal(d)` inside `to_big`) on every literal that takes the precision escape, even when it stays a double. `same_decimal` asks the same question in place: equal `leading_power` and equal significant digits. The Task 4 command, Release, ns, before then after, master last: `5e-324` `440`, `285` (master `224`); `1e-320` `388`, `283` (`214`); `0.1234567890123456789012` `693`, `562` (`892`); the other rows within one run's drift. The subnormals stay above master by `strtod`'s own cost.

One literal changes arm, seen with `scripts/native_probe literal`: past about 80 digits `BigReal` itself drops the far digits, so `0.1` followed by 80 zeros and a `1` compared equal to `0.1` and stayed `double 0.1`; read in place it is `BigReal 0.1`. At 70 zeros it was already a `BigReal`.
