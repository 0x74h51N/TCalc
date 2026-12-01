# BigReal outside the real domain

## A negative BigReal is a math error (2026-11-11, master be199f5)

`promote_complex` (`eval.cpp`) returns early when any operand is a BigReal, so a BigReal radicand or logarithm argument never reaches the BigComplex arm. `Calculator::sqrt(BigReal)`, `Calculator::root(BigReal)`, `Calculator::ln(BigReal)` and `Calculator::log(BigReal)` then reject the negative value with Math error. The test `domain :: a BigReal argument is never domain-checked` (`test_eval.cpp`) pins this on purpose: its comment says reading a BigReal as a double could underflow to 0 and force a complex op that is not warranted (since 2424521, 2026-07-13).

Math error, through `evaluate_branch`: `sqrt(-1e400)`, `√(-1e400)`, `(-1e400)⌄2`, `\root{-10^{400}}{}`, `(-10^{400})⌄4`, `⌄0.5`, `⌄2.5`, `⌄(-2)`, `sqrt(-1e-400)`, `(-10^{-400})⌄2`, `sqrt(-2e308)` (while `sqrt(-1.7e308)` is a double and works), `ln(-1e400)`, `log(-1e400)`, `log_{2}(-10^{400})`, `(-8)⌄(10^{400})`.

Works: odd integer degrees stay real, `(-10^{400})⌄3` is `-2.154434690031884e+133` and `⌄(-3)` is `-4.641588833612779e-134`. A complex operand already takes the BigComplex arm: `(-10^{400}+0i)⌄2` is `0+1e+200i`, `ln(-1e400+0i)` is `921.0340371976183+3.141592653589793i`.

The BigComplex kernels give the right value for every failing row: the `+0i` forms match mpmath (60 digits, rounded to 16) on sqrt, degrees 2, 4, -2, 0.5, 2.5, ln and log. So the bug is the routing in `promote_complex`, not a kernel.

The underflow worry in that test is real for a rule that reads a double: `10^{-400}` reads as `0.0`, and the Ln rule `x <= 0` would take it. `ln(10^{-400})` and `sqrt(10^{-400})` must stay BigReal (`-921.0340371976183`, `1e-200`); they do today.

## Next to it, not the same cause (2026-11-11, master be199f5)

- `asin`, `acos`, `acosh`, `atanh` have no BigReal or BigComplex arm: `asin(10^{400})` and `asin(10^{400}+0i)` are `unsupported operand type for asin` (#229).

## The power form of a root (2026-11-11, master be199f5)

The `OpId::Pow` row has a range rule and no domain rule, so a negative base with a non-integer exponent is never promoted: `Calculator::pow(double, double)` is `std::pow`, which returns nan. `(-4)^{0.5}`, `(-4)^{1/2}`, `(-4)^{\frac{1}{2}}`, `(-8)^{0.25}`, `(-4)^{-0.5}`, `(-4.5)^{0.5}` are `nan`, and `(-10^{400})^{0.5}` is `BigReal("nan")`. `(-8)^{1/3}` is `-2` from the Rational arm (`try_rational_pow`); `(-2)^{1/3}` has no rational root, falls back to double and is `nan`. `(-8)^{9e400/3e400}` and `(-8e400)^{9e400/3e400}` are `BigReal("nan")`: the exponent is 3 at 50 digits and below it in the guard digits, and Boost `pow` reads all of them; `(-8)⌄(9e400/3e400)` snaps the degree and is `-2`.

A complex base takes `std::pow`, the same `exp(y * log(x))` noise #228 removed from root: `(-4+0i)^{0.5}` is `1.2246467991473532e-16+2i`, `(-1e20+0i)^{0.5}` is `6.123233995736768e-07+10000000000.000004i`, `(-4+0i)^{-0.5}` is `3.061616997868383e-17-0.5i`. Integer exponents too: `(3+4i)^{2}` is `-6.999999999999997+24i`, `(1+i)^{2}` is `1.2246467991473532e-16+2i`.

`1 / (1 / n) == n` in double for every n from 2 to 39 (`python3 -c "print([n for n in range(2,40) if 1/(1/n)!=n])"` prints `[]`). The other way is not safe: 325 non-integers within 40 ulp of an integer from 2 to 1999 have a `1 / (1 / y)` that comes back as that integer, first `7.000000000000001`, `12.999999999999998`, `14.000000000000002`.

## Degree past the double range on BigComplex (2026-11-11, master be199f5)

`(-8+0i)⌄(10^{400})` is `1+0i`; mpmath gives `1+3.141592653589793e-400i`. `Calculator::root(BigComplex)` (`transcendental.cpp:226`) reads `1 / y` through `static_cast<double>`, where `1e-400` is `0`, so `as_int` gives 0 and `pow(x, 0)` returns 1. Boost's `pow(x, 1 / y)` on the same operands gives `(1, 3.1415926535897932385e-400)` (scratch probe). This is the near-integer BigReal degree #228's review raised and its findings called unreachable.

## Designs that delete more, rejected (2026-11-11, master be199f5)

- Drop the domain rules and retry a refused real kernel in complex. The real kernels of `asin`, `acos`, `acosh`, `atanh` (`trig.cpp`) and `pow(double, double)` (`arithmetic.cpp`) return nan instead of refusing, and the kernels also refuse what is not a domain question (degree 0, a zero radicand at a negative degree, log base 1). Telling the two apart needs a new error kind.
- Make root `pow(x, 1 / y)` and keep the exact steps in pow. An integer degree does not survive the double round trip: `1/(1/49)` is not `49`, and 360498 of the integers below 3000000 fail it (`python3 -c "print(sum(1/(1/n)!=n for n in range(1,3_000_000)))"`), so `x⌄49` would lose its exact path.
- Send every non-integer exponent to root as degree `1 / b`. 13893 of 100000 random exponents in `[-10, 10]` do not survive `1/(1/b)`, so a power that works today with such an exponent would move in the last digit.

## Branch review findings (2026-11-11, fix/bigreal-negative-root 9cffdb0 plus uncommitted Task 4)

- A positive integer power on Complex is `std::pow(x, m)` in double (`calc_detail::integer_power`), repeated squaring with a relative error near `m * eps`. `(1.001+0.001i)^{100}` is `1.0996606140809746+0.11022308918546997i`, mpmath `1.0996606140809762+0.11022308918547011i`; `(1.00000001i)^{1000000000}` is `22026.462386386662`, mpmath `22026.463354831518`. Master's `exp(b log a)` was closer there. Root's `1 / y` integer step had the same loss on master; Task 3 brought it to every `^{integer}`. A negative power already runs in BigComplex and matches mpmath.
- `to_big(const Rational &)` (`value.hpp:107`) is `BigReal(r.to_double())`, so a Rational degree lifted next to a BigReal radicand is the double `0.3333333333333333`. `(1e400)⌄(1/3)` is `1.000000000000153e+1200` on master and the branch (exact `1e+1200`); `(-1e400)⌄(1/3)` was a Math error on master and is `-1.000000000000153e+1200-5.231802747013751e+1184i` with Task 4. The exact arm reads a degree `1/3` as the power 3: `(-8)⌄(1/3)` is `-512`.
- Minor: the double `odd_integer` reads with the `1e-12` tolerance, the BigReal one at 50 digits, so `(-8)⌄3.0000000000001` is real `-1.9999999999999538` and `(-1e400)⌄3.0000000000001` is complex.

## Reading the odd root off a double exponent fails (2026-11-12, fix/bigreal-negative-root 88a1b5b)

Task 6 first gave the real kernels `if (a < 0 && !whole(b) && odd_integer(1 / b)) return root(a, round(1 / b))`, with Pow's rule reading the same `1 / b`. `odd_integer(double)` has the 1e-12 tolerance of `int_like`, so it read a near miss as a root: `(-2)^{1.0000000000001}` was `-2.0` and `(-2)^{0.3333333333333}` was `-1.2599210498948732`, both real where the principal value is complex. Dropping the tolerance does not save it: `1/(1/3)` is `3.0` but `1/(1/49)` is `49.00000000000001`. The double cannot tell `1/3` from a decimal near it; the exponent's denominator can, so the decision moved before the exponent leaves its fraction (`Trait::RootExponent` in `apply`). No complex code was removed: in a complex number set (#230) skipping that rewrite gives the principal value through the existing complex power.

## InverseDegree does not replace the reciprocal-degree branches (2026-11-12, fix/bigreal-negative-root 19bd4f3 plus uncommitted InverseDegree)

Tried: with `Trait::InverseDegree` in place, commenting out Root's `whole(1 / y)` branch in the double and BigReal kernels and the `!whole(1.0 / y)` term of Root's domain rule. Native 1359 and e2e 380 stay green, but a degree that is not a Rational still reaches them: `(-1e400)⌄(1e400/2e400)`, `(-8)⌄(1e400/2e400)` and `(-1e400)⌄(1e400/3e400)` turn from BigReal `1e+800`, `64`, `-1e+1200` into BigComplex with a `+0i`, and `(-8)⌄(1/π·π/2)` and `(-π)⌄(π/π/2)` from float into complex `+0j`. InverseDegree reads only a Rational degree; the branches read a computed double or BigReal one, so both stay.

## Boost's BigReal and BigComplex inverse trig, hyperbolic and cube root (2026-11-30, master 7c4d714, #229)

Digits right against python-flint (arb at 600 bits), from a throwaway build of each Boost function on `cpp_dec_float<50, std::int64_t>`: `atan`, `asin`, `acos`, `sinh`, `cosh`, `tanh` (Boost.Multiprecision) and `asinh`, `acosh`, `atanh`, `cbrt` (Boost.Math).

| Function | 1e-400 | 0.5 | 3^40 or 40 | 1e400 | domain edge |
| --- | --- | --- | --- | --- | --- |
| atan | 80 | 60 | 60 | 60 | |
| asin | 80 | 61 | | | 63 at 1-1e-30 |
| acos | 60 | 60 | | | 60 at 1-1e-30 |
| sinh | 80 | 52 | 60 at 40 | 60 at 100000 | |
| cosh | 80 | 52 | 60 at 40 | 60 at 100000 | |
| tanh | 80 | 52 | 61 at 40 | 80 | |
| asinh | 80 | 50 | 49 | 50 | |
| acosh | | 51 at 2 | 49 | 50 | 61 at 1+1e-30 |
| atanh | 80 | 49 | | | 50 at 1-1e-30 |
| cbrt | 61 | 61 at 2 | 80 at 1e60 | 60 | |

`cpp_complex_50` at `9007199254740993+i`, against mpmath at 50 digits: `atan`, `asinh` right to 49 to 50 digits; `asin`, `acos`, `acosh`, `atanh` to 32 to 36 in their smallest part (the `1.11e-16` parts). `sinh` and `cosh` give `inf+infi`, their value (about `10^(3.9e15)`) past `cpp_bin_float_50`'s range, and `tanh` gives `nan`, Boost's `tanh_imp` below (corrected 2026-12-01, a Boost row of `native_probe boost` on `cx50` built for the check and not kept).

On the branch cut python-flint takes the lower side for `asin`, `acos` and `atanh` of a real past 1; TCalc's double arm takes the upper (`asin(2)` is `1.5707963267948966+1.3169578969248166i`), so an expected value there is flint's conjugate.

`sinh(3^{40})` is `float inf` on master: the BigReal is demoted to a double and the double overflows; the value is `4.4400666436619268622e+5280007021694189188`.

## Boost's BigComplex on the branch cut (2026-11-30, master 7c4d714, #229)

- `cpp_complex_50` with a zero imaginary part takes the lower side of the cut for `asin` and `acos`: `asin(2)` is `(1.5707963,-1.3169579)`, `acos(2)` is `(0,1.3169579)`; the double arm (`std::asin` on `std::complex<double>`) gives `1.5707963267948966+1.3169578969248166i` and `-1.3169578969248166i`. `asin(-2)`, `acos(-2)`, `acosh(1/2)`, `acosh(-2)`, `atanh(2)`, `atanh(-2)` agree with the double arm.
- `atanh(1e400+0i)` in `cpp_complex_50` is `(-5.47382212627e-48,1.57079632679)`; the real part is `1e-400` (python-flint), lost to a difference.
- Boost.Math's complex `asin` (`boost/math/complex/asin.hpp`) does not compile on `std::complex<cpp_bin_float_50>`: it calls `std::fabs`.
- Probe: `g++ -std=c++20 -O1 t.cpp` printing `asin`, `acos`, `acosh`, `atanh` of `cpp_complex_50` at `2`, `-2`, `1/2`, `1e400`, `-1e400`.

## Speed of the new arms (2026-11-30, master 7c4d714 against feat/bigreal-arms-inverse-hyperbolic, #229)

`scripts/native_probe eval EXPR --unit rad --time 20`, both trees Debug (`CMAKE_BUILD_TYPE=Debug`), median ns of the whole eval:

Input | master | branch
--- | --- | ---
asinh(3^{40}) | 36801 | 463585
atan(3^{40}) | 36597 | 62087
cbrt(3^{42}) | 37137 | 62926
asin(10^{400}) | Math Error | 327222
asinh(2) | 4708 | 4641
sinh(1000) | 4649 | 19776

Only a BigReal argument, or a double result that overflows, pays: the slowest, Boost.Math's `asinh` on a BigReal, is under half a millisecond. An Int64 or double argument (`asinh(2)`) is unchanged.

## Boost's BigComplex inverse functions off the cut, against Kahan's formulas (2026-11-30, feat/bigreal-arms-inverse-hyperbolic e0fcce5, #229)

Boost 1.83's `complex_adaptor.hpp` computes them by the textbook formulas: `asinh(z) = log(z + sqrt(z^2+1))`, `asin(z) = -i·asinh(iz)`, `acos = π/2 - asin`, `atanh = (log(1+z) - log(1-z))/2`, `atan` from it. Each cancels for a large or a negative real part. Its `tanh_imp` sets the result to `±1` when the denominator is infinite but does not return, so the next lines overwrite it with `nan`.

Measured on a grid against python-flint: real part in `0, ±0.5, ±2, ±1e5, ±1e20, ±1e30, ±1e400, 1e-400`, imaginary part in `1e-400, -1e-20, ±1, 1e20, 1e400` (tanh only up to `|im| = 1e5`; a larger one is #260's reduction). Worst correct digits over the grid, the smaller of the two parts:

Function | Boost | Kahan
--- | --- | ---
asin | none (`0+1e400i`, `1e30+i` gives `0+infi`) | 49
acos | none (`1e400+1e-400i`) | 49
asinh | none (`-0.5+1e400i`; `-1e400+i` gives `-inf`) | 49
acosh | none (`0+1e-400i`) | 49
atan | none (`0+1e400i`) | 50, the poles `±i` aside
atanh | none (`0.5+1e400i`) | 49
tanh | none (`1e20+i` gives `nan`) | 50, an imaginary part below BigComplex's range shown as 0

Kahan's formulas, from "Branch Cuts for Complex Elementary Functions": `asin(z) = atan2(x, Re(ξη)) + i·asinh(Im(conj(ξ)η))` and `acos(z) = 2·atan2(Re ξ, Re η) + i·asinh(Im(conj(η)ξ))` with `ξ = sqrt(1-z)`, `η = sqrt(1+z)`; `acosh(z) = asinh(Re(conj(ξ)η)) + 2i·atan2(Im ξ, Re η)` with `ξ = sqrt(z-1)`, `η = sqrt(z+1)`; `atanh(z) = sgn(x)·log1p(4|x|/((1-|x|)^2+y^2))/4 + i·atan2(2y, (1-x)(1+x)-y^2)/2`; `asinh(z) = -i·asin(iz)`, `atan(z) = -i·atanh(iz)`. `log1p` needs the `overflow_error<ignore_error>` policy at `atan(±i)`.

On a zero imaginary part Kahan's side of the cut is not consistent in `cpp_bin_float`: `asin(2+0i)` takes the lower side and `asin(-2+0i)` the upper, the sign of the zero being lost. On the imaginary axis Boost and Kahan both give `asinh(0-2i) = -1.3169578969248167-1.5707963267948966i`, where the double arm gives `1.3169578969248166-1.5707963267948966i`; `atan(0±2i)` agrees with the double arm. One flint reference at 4000 bits was wrong (`atan(1e400+1e-400i)` imaginary part `9.99946e-1201`); at 12000 bits it is `1e-1200`, which Kahan gives.

Probe: the throwaway harness reads `fn re im` lines and prints Boost's and Kahan's parts at 60 digits; the grid script compares them to `acb(...).fn()` at `ctx.prec = 4000`.

Speed after the Kahan kernels (Task 3), `evaluate_branch` timed with `timeit`, best of 5 x 2000, both trees built by `make native-build` (2026-11-30): `asin(10^{20}+i)` 169.0 us at e0fcce5 (a wrong result) and 240.8 us with Kahan; `atanh(10^{400}+i)` 297.1 us and 106.9 us; `asin(2+i)` (the double arm) 19.5 us and 19.3 us.

A nan BigComplex reached Boost.Math's real `asinh` inside the Kahan formulas and its default `domain_error` policy threw, aborting the smoke run (`smoke stress :: ops :: asin :: bigcx (nan,0)`); the policy now ignores domain errors too, so nan stays a value as in Boost.Multiprecision.

`atan(±i)` after the BigCx arms (whole review, 2026-11-30): the double arm's `0+inf·i` reran in the BigCx arm and `from_radians` multiplied it by the complex factor `1+0i`, giving `nan+infi` (master `complex infj`). The BigComplex `to_radians` and `from_radians` now scale each part by a real factor; `scripts/probe eval 'atan(i)' --unit rad` gives `BigComplex infi`.
