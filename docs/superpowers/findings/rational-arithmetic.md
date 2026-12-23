# Rational arithmetic

## 2026-12-22: the cost of an integer computed as a Rational (#357)

Release builds of `native_probe` in a scratch build directory (the in-place build is Debug), `--time N` is the median of N runs, two runs within 3%. Master ed970c5 and fix/big-integer b0c0459 give the same numbers.

- `native_probe kernel + int:2 int:3 --arms --time 500000`: the `Rational` kernel 244 ns, `double` 16 ns, BigReal (Debug) 387 ns. In the Debug build the `Rational` kernel is 2210 ns, since the int256 templates are not inlined.
- `native_probe eval EXPR --time 200000`: `1+2+3+4+5+6+7+8+9+10` 3.45 µs against `1e0+2e0+…+10e0` 1.37 µs; `7*6` 458 ns against `7e0*6e0` 244 ns.
- `native_probe eval --no-closed-forms EXPR --time 20`: `\sum_{n=1}^{10000} n*n` 8.0 to 8.3 ms against `\sum_{n=1}^{10000} n*1e0*n` 4.0 ms.
- The cost is the arithmetic, not the type: `Calculator::add`, `sub`, `mul` and `div` of two Rationals widen to `boost::rational<int256_t>` (`widen`, `narrow` in `calc/internal/helpers.hpp`) and reduce with a 256-bit gcd even when both denominators are 1. Building a `Rational` from an int64 runs no gcd.

A standalone C++ loop, `g++ -O2 -std=c++20`, 1024 random pairs (numerators within $\pm 10^5$, denominators 1 to 1000) times 2000. It is a throwaway, because the probe times only TCalc's own kernels, not an alternative wide type:

- int256 (today) against `boost::rational<__int128>`: whole values add 325 to 83 ns, multiply 322 to 95 ns; fractions add 512 to 490 ns, multiply 511 to 546 ns. The int128 gcd is a software division, so a fraction gains nothing. Two int64 parts need no more than int128: `9c120e9`, which brought int256, gives the widest add as 38 digits.
- An int64 path for fractions (gcd cross-reduction, `__builtin_mul_overflow` and `__builtin_add_overflow`): add 512 to 170 ns, multiply 511 to 180 ns, with the same result as int256 on all 1024 pairs. An overflow-checked int64 add or multiply of two integers alone takes 0.4 ns.
- An int64 intermediate overflows while the result fits: `4611686018427387905/3+4611686018427387907/3` is `Rational 3074457345618258604/1` today (flint agrees), the int64 path overflows on it, and the BigReal arm with `value.hpp`'s lifts gives `3074457345618258603.999…` (`native_probe kernel + rat:4611686018427387905/3 rat:4611686018427387907/3 --arms`).
- The same sum of BigReal operands end to end (`scripts/probe layers` and `scripts/probe eval` on `1537228672809129301.666…667+1537228672809129302.333…333`, 75 digits each): the binding holds `3074457345618258603.999…`, the written result is `3074457345618258604`, `floor` gives `3074457345618258604` and `mod(…,7)` gives `4` (flint agrees), both through `snap_integer`. Only the held digits are off. Decision (human agent, 2026-12-22): Rational arithmetic in int64 only, an overflow goes to BigReal, and the row is tested at its held digits (#358).
