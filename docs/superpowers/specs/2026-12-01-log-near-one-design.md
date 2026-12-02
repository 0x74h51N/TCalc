# ln and log of a fraction near 1

Issue #278, milestone 22 (First release). Measured on 2026-12-01 with `scripts/probe eval`, `layers` and `grade` (`--unit rad --ref`, python-flint at 80 digits) and `scripts/native_probe apply` on chore/probe-grade-bigcomplex ab8550e, which is master 41e54e4 plus probe changes only. Remeasured on 2026-12-02 on master e0c7c67: every row the same; the sample and its numbers are in [log-near-one.md](../findings/log-near-one.md).

## The bug

`ln` has a double, a Complex, a BigReal and a BigComplex kernel and no Rational one (`calc/pub/calculator.hpp`), so `coerce` turns a Rational into a double before the kernel. `log` has a Rational kernel, but only for an exact answer (`exact_rational_log`: `log(100)` is `2`, `log(1)` is `0`); any other fraction throws, and the retry in `apply` (`eval/eval.cpp`) casts it to a double the same way. A log with a base is the same `Log` op with the base as its second operand, written here as `native_probe` writes it: `log rat:1000000000000000001/1000000000000000000 int:2`.

The cast rounds `x` by up to half an ulp, and the log carries that error into its result multiplied by $1/|\ln x|$. Near 1 the factor is unbounded: a fraction within half an ulp of 1 becomes `1.0` and its log `0`, every digit lost. Further out it still costs digits: `ln` of the inexact fractions in $[1/2, 7/4]$ is off by 9 ulp or more on 321 of the 1626 measured below, `log` on 322.

A fraction past int64 is already a BigReal and is right: `ln(1+10^{-30})` is `BigReal 9.99999999999999999999999999999500…e-31`. Only a fraction int64 holds loses its value.

Three more forms lose the same way:

- A negative fraction: `ln(-1000000000000000001/1000000000000000000)` is `3.141592653589793i`, its real part `1e-18` lost; `log(-1000000000000000001/1000000000000000000)` is `1.3643763538418412i`, its real part `4.342944819032518e-19` lost.
- A base near 1: `log int:2 rat:1000000000000000001/1000000000000000000` is a Math error, because the base becomes `1.0` and `log(double, double)` refuses a base of 1.
- A base other than 10: `log rat:1000000000000000001/1000000000000000000 int:2` is `0.0`.

## The measurement

Fractions near 1 at every distance from `1e-17` to `1` (denominators `999999999999999989`, `9007199254740881`, `1000003`, `59`), and every `n/d` with `n < 120`, `d < 60`. The path as it is runs through `calc_native.apply`, the candidate is computed beside it, and both are graded against python-flint. The sample's definition, the method and every number are in [log-near-one.md](../findings/log-near-one.md); the first measurement's tables were not kept, and the numbers below are the remeasurement's.

The bullets below grade the candidate in double, `log1p`; it is what arm64 macOS runs (see Long double, and macOS). The long double path TCalc takes on Linux is 0 ulp on every row of the measured band sample and never worse than today; past the sample `ln(618/617)` is 1 ulp off, the long double rounded twice ([log-near-one.md](../findings/log-near-one.md)).

- `log1p((n - d) / d)` is the candidate: `n - d` is exact in int64 (both are positive), and only the quotient rounds, so the log no longer multiplies a rounding of `x`. Its own error is multiplied by $|x - 1| / x$, under 1 for every $x > 1/2$.
- Below $x = 1/2$ the cast path is never more than 1 ulp off, and the candidate is worse (`ln`, $1/4 \le x < 1/2$: 93 rows worse, 35 better). Inside $[1/2, 7/4]$, inexact fractions: `ln` 1058 rows better, 77 worse, the cast path up to every digit, the candidate never more than 1; `log` 995 better, 83 worse, the candidate never more than 2 (20 rows). In $(7/4, 2]$ both paths are within 1 ulp; the candidate is better on 55 rows (`ln`) and 41 (`log`), worse on 29 and 28. The cast path is 2 ulp or more only from $x = 0.6078$ to $1.6364$ (`ln`) and $0.5745$ to $1.7241$ (`log`).
- Base ten: `log1p(r) * log10(e)` is better than `log1p(r) / ln(10)`. In $[1/2, 7/4]$ the product has 20 rows at 2 ulp and none past; the quotient has 107 at 2 ulp and one at 3.
- A fraction the cast holds exactly (a power of two denominator, a numerator at most $2^{53}$) loses nothing to the cast, and the candidate is the worse one there: `ln(13/8)`, `ln(25/32)`, `ln(41/32)`, `ln(49/32)`, `ln(13/16)` are 0 ulp on the cast path and 1 ulp on the candidate.
- The quotient computed as C++ does it, `double(n - d) / double(d)`, gives the same grades as a correctly rounded one.
- The rows that get worse go from 0 to 1 ulp, and none past it (2 ulp for 20 `log` rows): neither path is correctly rounded, and which one lands on the nearest double is the last bit. A correctly rounded log is #275.
- The band: $[1/2, 2]$ is the best of the bands measured. Narrower bands (`[1/2, 7/4]`, `[4/7, 7/4]`, `[3/5, 5/3]`, `[2/3, 3/2]`) make fewer rows worse than today but leave more rows off: `ln` 1089 rows off at $[1/2, 2]$, 1115 to 1206 narrower; `log` 1381, 1394 to 1465; at $[2/3, 3/2]$ 15 `ln` rows and 42 `log` rows are 2 ulp off. The ends of $[1/2, 2]$ are tested with no product, so no int64 overflow.
- This is the default path of #275, a double within 1 ulp at double speed: no BigReal, one `log1pl` and one division in long double. In double, `log1p(r) * log10e`, `log` is 2 ulp off on 20 rows, which the human agent does not accept; in long double both `ln` and `log` are 0 ulp on every row of the band (below).

## Approaches

- A. `ln` gets a Rational kernel that returns a double or a Complex, and `log1pl` from the exact parts in long double where the cast loses digits; `log` keeps its exact kernel and gets an exact retry that does the same. Chosen; below.
- B. Retry a fraction near 1 in BigReal and narrow the result. Rejected: the result is a BigReal where every other `ln` of a fraction is a double, and a BigReal `ln` costs a BigReal evaluation for an answer a double holds.
- C. A rule in the exact rule table (`eval/exact.cpp`). Rejected, as for #262: the exact arms come from the kernel signatures, and `with_exact_retry` is the mechanism the op rows already have for an answer computed from exact operands (`Pow`'s `exact_power`).
- D. An `ln` Rational kernel exact only at 1 that throws for every other fraction, with the value from an exact retry. Rejected: every `ln` of an integer or fraction would pay a C++ exception. `native_probe apply ln int:3 --time 2000` is 1592 ns today, `apply log int:3` (whose Rational kernel throws) is 7066 ns. The exact trig work rejected a throwing Rational arm for the same reason (1058 ns against 5.7 ns).
- E. A negative fraction in an exact retry on the `Ln` row, after the Rational kernel threw for it (the first version of this spec). Rejected: every `ln` of a negative integer or fraction would pay the exception. `ln(-2)` is 2485 ns today; the same throwing path on `log int:-2` is 8184 ns (`native_probe apply … --time 5001`, 2026-12-02).
- F. A Rational reading of the domain rule, so a negative fraction goes to the Complex kernel before any kernel runs. Rejected: no exception, but the Complex kernel gets the cast, and `ln(-1000000000000000001/1000000000000000000)` keeps losing its real part. The human agent decided a negative near -1 is not left wrong.

## The design

Every check below is decided on the integers, before a log is taken, and each one names the input it is there for. No check runs twice on one path.

- `bool double_holds(const Rational &x)` in `types.hpp`, an overload beside `double_holds(std::int64_t)`: the denominator is a power of two (`std::has_single_bit`) and `double_holds(numerator)`. The cast holds `x` exactly.
- `long double calc_detail::log_fraction(const Rational &x)` in `calc/internal/helpers.hpp`: $\ln|x|$ for `x != 0` in long double, the one definition `ln` and `log` share. `diff` is $|n| - d$, computed as `n - d` or `-(n + d)` so `n` is never negated (`ln(-9223372036854775807-1)` reaches the kernel with the numerator $-2^{63}$). In the band, $1/2 \le |x| \le 2$, tested as `diff <= d` for `diff >= 0` and `-diff <= diff + d` for `diff < 0`: `log1pl(diff / d)`; outside it: `logl(|n| / d)`. No check for the cast here: inside the band `log1pl` and `logl` miss the same one row of the 163 the cast holds, and outside it `logl` is the better path (Long double section).
- `std::variant<double, Complex> Calculator::ln(const Rational &a) const` in `calc/transcendental.cpp`:
  - `require(a.numerator() != 0)`: `ln(0)` is the Math error it is today. Today the catch of `apply` (`eval.cpp:471`) answers every throw of a Rational kernel by casting and running the double path, where the domain rule promotes the zero and the Complex kernel raises the error a second time. This kernel answers every nonzero operand, so its one throw is the error itself: the `Ln` row gets a new value of the existing `Trait` enum (`ops.hpp`, 5 of the 8 bits of `TraitMask` used), `RationalFinal`, and the catch rethrows when the row has it (`if (!has_arm(…, Arm::Rat) || ops::has_trait(id, ops::Trait::RationalFinal)) throw;`). The zero is checked once. `log(0)` is checked once too, by the `require` of the `Log` retry below; its Rational kernel does not check a zero (`exact_int_log` falls out as `nullopt`).
  - the real part: `std::log(|a.to_double()|)` when `double_holds(a)`, else `log_fraction(a)` rounded once. On 2787 fractions the cast holds, `std::log` of the cast is off on none and `log_fraction` on 5, never the better one: `ln(4503599627370495/4503599627370496)`, `ln(1125899906842617/1125899906842624)`, `ln(51/4)` are 1 ulp through `log_fraction`. It also keeps `ln(2)`, `ln(3)`, `ln(-2)` the double they are today.
  - `a < 0`: `Complex(real, std::numbers::pi)`, the imaginary part the Complex kernel gives today on every one of the 4661 negatives of the sample.
  - `coerce` now lifts an Int64 to this arm (`exact_lift_accepts`). No exception for a nonzero operand, so no exact retry on the `Ln` row. `dispatch` wraps the result with `to_value`; one overload for `std::variant<double, Complex>` in `value.hpp`, beside the one for `CollectionItem`. A double from a Rational kernel has its precedent in `real_power(const Rational &, const Rational &)`.
- `std::optional<Value> detail::exact_log(const Calculator &, std::span<const Value>)` in `parser/pub/ops.hpp`, beside `exact_power`, on the `Log` row with `with_exact_retry`. It runs after `exact_rational_log` refused, so `log(100)`, `log int:8 int:2`, `log(1)` stay exact. `coerce` made both operands Rational (the default base `kDecimalBase` too). In order:
  - `b <= 0`: nothing. `log int:-8 int:-2` goes on to the Complex path, `1.0928406470908163-0.42078724841586035i` (`log-of-power-negative-base-declines-to-numeric`, `test_eval_e2e.py:680`), `log int:4 int:-2` to the Math error.
  - `require(x != 0 && b != 1)`: `log int:0 int:2` would be `-inf` from `logl(0)`, `log int:-5 int:1` a division by `logl(1) = 0` (today `inf+infi`, #301; `log int:5 int:1` is the Math error today through the double kernel). The throw ends `apply`, so the double path does not check them again.
  - the value, in long double, rounded once: at base ten (`b == Rational(10)`) `log_fraction(x) * std::numbers::log10e_v<long double>`, at any other base `log_fraction(x) / log_fraction(b)`; for `x < 0` the real part of a Complex whose imaginary part is `π * log10e` at base ten (`1.3643763538418414`) and `π / log_fraction(b)` at any other. The base-ten branch is for macOS, where long double is double: there the product leaves 20 rows of $[1/2, 2]$ 2 ulp off and the quotient 107 at 2 and one at 3 ([log-near-one.md](../findings/log-near-one.md)). On Linux the two give the same double on all 11847 rows measured (the sample, its negatives, the powers of ten, the int64 edge), and the product is not slower: 21.6 ns a call against 22.5 for the quotient (throwaway `g++ -O2`, 2026-12-02).
- The retry runs for every `log` the exact kernel refused: where the cast holds `x` and `b` too, the double path is not the better one. On 1633 such rows at base ten the double path of today is off on 126 and the retry on none (`log int:11 int:10`: today `1.041392685158225`, 1 ulp; the retry `1.0413926851582251`); on 9798 rows at bases 2, 3, 1/2, 3/2, 7, 5/4, today off on 3423, the retry on 2, worse than today on 1 (`log rat:363/16 rat:3/2`, 1 ulp). A decline there has no input it is right for, so there is none.
- Measured on x86-64 Linux, 2026-12-02, e0c7c67 (throwaway C++ programs, `g++ -O2`, graded against python-flint at 400 bits):
  - base ten, 4132 positive `x` where the cast does not hold `x`: the retry 0 ulp on every row, the double path of today 1781 rows off;
  - bases 2, 3, 1/3, 7/5, 10/3, 1/10, 5/2, 30636 rows where the cast does not hold `x` or `b`: the retry 9 rows 1 ulp off and none past, today 18668 rows off;
  - negatives, `log_fraction` as written above: 4669 rows at base 10 (the sample, the int64 edge and `-2^63`), real and imaginary part 0 ulp on every row; 4668 rows at each of bases 2, 3, 7, 1/2, `9223372036854775807`, `1000000000000000001/1000000000000000000`, `999999999999999999/1000000000000000000`, the imaginary part 0 ulp on every row, the real part 1 ulp off on at most 2 rows (`log rat:-81/34 int:2`) and none past;
  - `log(-10^k)` and `log(-1/10^k)`, `k` from 1 to 18: a whole real part, 0 ulp.

## Cases

The ulps column is how far from python-flint's value the row may be, as the ulp table of the e2e tests reads it: 0 where the row is the nearest double.

Input | Expected | ulps | Now (ab8550e)
--- | --- | --- | ---
ln(999999999999999999/1000000000000000000) | -1e-18 | 0 | 0.0
ln(1000000000000000001/1000000000000000000) | 1e-18 | 0 | 0.0
ln(1+10^{-18}) | 1e-18 | 0 | 0.0
ln(9007199254740993/9007199254740992) | 1.1102230246251565e-16 | 0 | 0.0
ln(9223372036854775807/9223372036854775806) | 1.0842021724855044e-19 | 0 | 0.0
ln(-1000000000000000001/1000000000000000000) | 1e-18+3.141592653589793i | 0 | 3.141592653589793i
ln(-999999999999999999/1000000000000000000) | -1e-18+3.141592653589793i | 0 | 3.141592653589793i
log(1000000000000000001/1000000000000000000) | 4.342944819032518e-19 | 0 | 0.0
log(999999999999999999/1000000000000000000) | -4.342944819032518e-19 | 0 | 0.0
log(-1000000000000000001/1000000000000000000) | 4.342944819032518e-19+1.3643763538418414i | 0 | 1.3643763538418412i
log(-1) | 1.3643763538418414i | 0 | 1.3643763538418412i (1 ulp)
log(-2) | 0.3010299956639812+1.3643763538418414i | 0 | 0.30102999566398114+1.3643763538418412i (1 ulp, 1 ulp)
log(-1000) | 3+1.3643763538418414i | 0 | 2.9999999999999996+1.3643763538418412i
log rat:1000000000000000001/1000000000000000000 int:2 | 1.4426950408889633e-18 | 0 | 0.0
log int:2 rat:1000000000000000001/1000000000000000000 | 6.931471805599453e+17 | 0 | Math error
log rat:4/3 int:3 | 0.2618595071429149 | 0 | 0.2618595071429148 (2 ulp)

`log rat:… int:2` and `log rat:4/3 int:3` are 0 ulp in long double (measured above); the base-near-1 row, `log1pl(1) / log1pl(1e-18)` (2 is an end of the band), is `6.931471805599453e+17`, 0 ulp. The imaginary part of a negative's `log` is 0 ulp in long double, 1 ulp off today. `-2` is in the sample (`2/1`), so its real part is 0 ulp too. The double `log` keeps `std::log10` for base ten so that `log(1e21)` is exactly `21` (`transcendental.cpp:159`); the retry's `log_fraction(x) * log10e` gives a whole real part on every power of ten measured, `log(-10^k)` and `log(-1/10^k)` for `k` from 1 to 18, all 0 ulp, where the Complex kernel gives `log(-1000)` `2.9999999999999996` today.

Guards, unchanged:

Input | Value | ulps
--- | --- | ---
ln(1) | float 0.0 | 0
ln(1/2) | -0.6931471805599453 | 0
ln(2) | 0.6931471805599453 | 0
ln(13/8) | 0.4855078157817008 | 0
ln(24/47) | -0.672093771362113 | 0
ln(1/3) | -1.0986122886681098 | 0
ln(3) | 1.0986122886681098 | 0
log(2) | 0.3010299956639812 | 0
log(1/2) | -0.3010299956639812 | 0
log(1) | Rational 0 | exact
log(100) | Rational 2 | exact
log int:8 int:2 | Rational 3 | exact
ln(0) | Math error |
ln(-2) | 0.6931471805599453+3.141592653589793i | 0
log rat:1000000000000000001/1000000000000000000 int:1 | Math error |
log rat:1000000000000000001/1000000000000000000 int:-2 | Math error |
ln(1+10^{-30}) | BigReal 1e-30 at 20 digits |

The Expected column is python-flint's value rounded to a double, read from the `apply` row of `scripts/probe layers --ref`. A based row is not read there: `probe eval` does not grade a row with a subscript, and the `apply` row of `layers` grades `Log` as base ten whatever its base (`_log10` in `scripts/probes/grade.py`). The two based rows with a value were checked as a quotient of two `ln`, which `probe eval --ref` grades: `ln(1000000000000000001/1000000000000000000)/ln(2)` expects `1.4426950408889633e-18`, `ln(4/3)/ln(3)` expects `0.2618595071429149`. The base-near-1 row is `ln(2) = 0.69314718055994530942` over `ln(1000000000000000001/1000000000000000000) = 9.999999999999999995e-19`; `ln(2)/ln(…)` is the same Math error today.

## Long double, and macOS

The human agent does not accept 2 ulp and chose long double (2026-12-02). `n - d` and `d` are int64, exact in the 80-bit long double of x86-64 Linux (64-bit mantissa), so only the quotient rounds, at `2^-64`. `log_fraction` returns the long double; `ln` rounds it to double once; `log` multiplies it by `log10(e)` at base ten, or divides it by the base's at any other, and rounds once. Outside the band, on 2826 fractions, `logl(|n|/d)` is 1 ulp off on 2 rows (`ln(4/51)`, `ln(51/4)`) where `std::log` of the cast is off on 597, at 19.5 ns against 5.3 ns. On the 1890 inexact fractions of $[1/2, 2]$ (a throwaway C++ program, `g++ -O2`, glibc), `log1pl` is 0 ulp for `ln` and for `log` on every row (not every fraction of the band: `ln(618/617)` is 1 ulp off), 23.0 ns a call against 7.4 ns for `log1p(r) * log10e`.

On arm64 macOS long double is double, so there the path is `log1p(r) * log10e` in double: 20 `log` rows at 2 ulp, and 106 `ln` and 111 `log` rows 1 ulp worse than today's cast path. That is a macOS regression, recorded in [macos-regressions.md](../findings/macos-regressions.md). There is no macOS machine here; the macOS numbers are the double path run on Linux.

The 20 rows of $[1/2, 2]$ where `log1p(r) * log10e` is 2 ulp off (a throwaway C++ program, `g++ -O2`, graded against python-flint at 400 bits; Expected is flint's value rounded to a double):

Input | Expected | log1p(r) * log10e
--- | --- | ---
log(11/19) | -0.23736091579460392 | -0.23736091579460386
log(16/27) | -0.22724378150306254 | -0.2272437815030625
log(20/33) | -0.2174839442139063 | -0.21748394421390624
log(34/45) | -0.12173359673308856 | -0.12173359673308853
log(13/17) | -0.11650556907143717 | -0.11650556907143714
log(33/43) | -0.11495451570169905 | -0.11495451570169903
log(33/38) | -0.06126965673892268 | -0.061269656738922665
log(37/42) | -0.05504756633090547 | -0.055047566330905455
log(41/44) | -0.030668819766451937 | -0.03066881976645193
log(44/47) | -0.028645181449530033 | -0.028645181449530027
log(9007199245733682/9007199254740881) | -4.342944698377176e-10 | -4.342944698377177e-10
log(9007199254456048/9007199254740881) | -1.3733614264255939e-11 | -1.3733614264255936e-11
log(999999999999968366/999999999999999989) | -1.373369440122675e-14 | -1.3733694401226747e-14
log(9007199254740879/9007199254740881) | -9.64327466553299e-17 | -9.643274665532993e-17
log(9007199254740890/9007199254740881) | 4.3394735994898433e-16 | 4.3394735994898423e-16
log(61/57) | 0.029454979338275636 | 0.02945497933827563
log(72/55) | 0.11696980693702462 | 0.11696980693702459
log(43/25) | 0.23552844690754893 | 0.23552844690754887
log(68/39) | 0.24144430567973713 | 0.24144430567973707
log(82/47) | 0.24171599444799924 | 0.24171599444799918

They are the macOS rows to watch. Every candidate and its numbers (double and `fma`, Boost's `log1p`, `cpp_double_double`) are in [log-near-one.md](../findings/log-near-one.md).

## Not in this spec

- Trig of an Int64 past $2^{53}$ (`sin(9007199254740993)`, `sin(1000000000000000001)`, `cos(9223372036854775807)`, `tan(9007199254740995)`, from the issue's comments): the same cast in `coerce` (`native_probe promote sin int:9007199254740993`: `coerce float 9007199254740992.0`), wrong from the first digit in radians (`sin(9007199254740993)` is `-0.848925964814655`, flint `-0.9034039880133538`), but `log1p` does not reach it and the fix is another: #299.
- A correctly rounded log, and the 1 ulp rows either path leaves: #275.
- `ln(1)` costs 10058 ns against 1396 for `ln(2)`: a zero result reruns the op in BigReal. The new kernel keeps that as it is; #300.
- A double operand near 1 (`ln(1.000000000000000001e0)` is a double literal): the value is `1.0` before any op runs. The same for a double base: `log rat:1000000000000000001/1000000000000000000 dbl:2` stays `0.0`.
- `--ref` reading `Log`'s base: `grade` grades every `Log` row as base ten. It is a probe fix of its own, on the probe branch.

## Tests

The result of an op is tested end to end with the binding first (`tests.md`), in the existing tables; no new test function and no new native table. Each row is red today or pins a check of The design section by its input.

- `ROOT_CASES` of `tests/py/e2e/test_eval_e2e.py` (`RootCase`, `test_root_correctly_rounded`), ulps 0, not the golden table, whose `pytest.approx` would pass `0.0` for `1e-18`:
  - red today: `ln(999999999999999999/1000000000000000000)`, `ln(1000000000000000001/1000000000000000000)`, `ln(9007199254740993/9007199254740992)`, `ln(9223372036854775807/9223372036854775806)`, `ln(-1000000000000000001/1000000000000000000)`, `ln(7/3)` (`logl` outside the band: today `0.8472978603872037`, 1 ulp, expected `0.8472978603872036`); `log(1000000000000000001/1000000000000000000)`, `log(-1000000000000000001/1000000000000000000)`, `log(-1)`, `log(-1000)`, `log(11)` (today `1.041392685158225`, 1 ulp);
  - a check by its input: `ln(4503599627370495/4503599627370496)` `-2.2204460492503136e-16` (the cast branch), `ln((-9223372036854775807-1))` `43.66827237527655+3.141592653589793i` (`n` never negated; the existing `I64_MIN`);
  - `log(11/19)` `-0.23736091579460392`, green today: the first of the 20 rows a double path leaves 2 ulp off, which is why the path is long double.
- Native `apply` rows, for a log with a base, which has no flat text form (`log(-5, 1)` is `log takes 1 argument`), in the existing `range_promotion_value_cases` of `src/native/tests/unit/test_eval.cpp` (`ApplyValueCase`, `EXPECT_EQ` on the `Value`): `log rat:1000000000000000001/1000000000000000000 int:2` `1.4426950408889633e-18`, `log int:2 rat:1000000000000000001/1000000000000000000` `6.931471805599453e+17`, `log rat:4/3 int:3` `0.2618595071429149`, all red today. The `require` takes `log int:-5 int:1` (red today, `inf+infi`) and `log int:0 int:2`, each a single `TEST_CASE` with `EXPECT_THROWS`, as `tests.md` keeps throw rows.
- Already held, no new row: `ln(0)` (`e^{ln(0)}` evaluates it, `exact.cpp:152`, error table `:898`), `ln(-1)` and `log(-1)` in the golden table (`:119`, `:120`, `pytest.approx` passes the new `log(-1)`), `ln(2)` (`:1649`), `ln(1)` (`:341`), `log 1000` (`:660`), `log int:-8 int:-2` (`:680`, the `b <= 0` line), `log(-1e400)` (`:436`, the BigComplex arm).
- The 0 ulp rows hold on x86-64 Linux, where CI runs (every workflow is `ubuntu-24.04`). On arm64 macOS they fail by the amounts in [macos-regressions.md](../findings/macos-regressions.md); the tests do not branch on the platform.
- `native_probe apply … --time 2000` on `ln int:3`, `ln int:-2` (a negative integer now reaches the Rational kernel instead of the Complex one), `log int:-2` and `log int:2` (both now end in the retry), measured before the change on the same machine and after it; none slower by more than noise. The numbers go in the PR.
