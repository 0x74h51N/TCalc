/*
 * TCalc - High-performance native scientific calculator
 * Copyright (C) 2025 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <variant>

#include <boost/math/constants/constants.hpp>
#include <boost/math/policies/policy.hpp>
#include <boost/multiprecision/cpp_int.hpp>

#include "calc/pub/calculator.hpp"
#include "calc/pub/error_messages.hpp"
#include "value.hpp"

namespace calc_detail {

constexpr double kDefaultEpsilon = 1e-12;

namespace policies = boost::math::policies;
/// Past BigReal's range a Boost.Math call that throws by default returns inf instead, as Γ does.
using InfOnOverflow = policies::policy<policies::overflow_error<policies::ignore_error>>;
/// Twice BigReal's digits, with its 64-bit exponent, for a kernel whose rounding to an
/// integer needs more than BigReal's own last digit.
using WideReal = boost::multiprecision::number<
    boost::multiprecision::cpp_dec_float<2 * kBigRealPrecisionDigits, std::int64_t>>;

[[noreturn]] inline void math_error() {
    throw CalculatorError("Math error");
}

inline void require(bool ok) {
    if (!ok) {
        math_error();
    }
}

inline bool int_like(double x, double eps = kDefaultEpsilon) {
    const double rounded = std::round(x);
    return std::abs(x - rounded) <= eps;
}

inline void require_nonzero(double x) {
    require(x != 0.0);
}

inline void require_nonzero(std::int64_t x) {
    require(x != 0);
}

inline void require_nonzero(const BigReal &x) {
    require(x != 0);
}

// cpp_int's own zero divisor throws a std::overflow_error, which apply's catch does not read.
inline void require_nonzero(const BigInt &x) {
    require(x != 0);
}

inline void require_nonzero(const boost::rational<std::int64_t> &x) {
    require(x != 0);
}

template <class T> struct DivRem {
    T quot;
    T rem;
};

using tcalc::checked_div;
using tcalc::kBigRealRightDigits;
using tcalc::round_bigreal;
using tcalc::snap_integer;

/// Whether y is an integer, read exactly, as std::pow reads its exponent.
inline bool whole(double y) {
    return std::floor(y) == y;
}

/// Whether y is an integer, read exactly, guard digits included.
inline bool whole(const BigReal &y) {
    using boost::multiprecision::floor;
    return floor(y) == y;
}

inline bool whole(const Rational &y) {
    return y.denominator() == 1;
}

/// The integer y stands for, as an int64; an integer-only reader takes it, not its double.
inline std::optional<std::int64_t> whole_int64(const BigReal &y) {
    static const BigReal kMax(std::numeric_limits<std::int64_t>::max());
    static const BigReal kMin(std::numeric_limits<std::int64_t>::min());
    const BigReal n = snap_integer(y);
    if (!whole(n) || n > kMax || n < kMin)
        return std::nullopt;
    return n.convert_to<std::int64_t>();
}

/// Whether y is an integer at the digits BigReal's arithmetic is right to, not off its noise.
inline bool snapped_whole(const BigReal &y) {
    return whole(snap_integer(y));
}

/// A double has no guard digits; this arm serves the rules written for both types.
inline bool snapped_whole(double y) {
    return whole(y);
}

/// Whether a degree is an odd integer, the one degree a negative radicand has a real root at.
inline bool odd_integer(double y) {
    return int_like(y) && std::fmod(std::round(y), kParityModulus) != 0.0;
}

inline bool odd_integer(const BigReal &y) {
    using boost::multiprecision::fmod;
    return snapped_whole(y) && fmod(snap_integer(y), BigReal(kParityModulus)) != 0;
}

inline bool odd_integer(std::int64_t n) {
    return n % kParityModulus != 0;
}

inline bool odd_integer(const BigInt &n) {
    return n % kParityModulus != 0;
}

/// v as an int when it is one, read on its own type: a BigComplex part cast to double turns
/// 1e-400 into 0.
template <class T> std::optional<int> as_int(const T &v) {
    using std::floor;
    using Lim = std::numeric_limits<int>;
    if (floor(v) != v || v < Lim::min() || v > Lim::max())
        return std::nullopt;
    return static_cast<int>(v);
}

/// x^m by repeated squaring, exact where exp(m log x) leaves noise. Past the range the
/// product's inf * inf is NaN where pow keeps the inf, so that is left to pow.
inline std::optional<BigComplex> integer_power(const BigComplex &x, int m) {
    using boost::multiprecision::isfinite;
    BigComplex r = boost::multiprecision::pow(x, m);
    if (!isfinite(r.real()) || !isfinite(r.imag()))
        return std::nullopt;
    return r;
}

/// The same for a double base, run in BigComplex: squaring in double loses about m ulp, and
/// a reciprocal there moves the last digit. A result past double range is left to pow too.
inline std::optional<Calculator::Complex> integer_power(Calculator::Complex x, int m) {
    const auto big = integer_power(BigComplex(x.real(), x.imag()), m);
    if (!big)
        return std::nullopt;
    const Calculator::Complex r(static_cast<double>(big->real()), static_cast<double>(big->imag()));
    if (!std::isfinite(r.real()) || !std::isfinite(r.imag()))
        return std::nullopt;
    return r;
}

/// Truncated division: quotient toward zero, plus its remainder. A quotient checked_div cannot
/// shorten may still land just under its integer, and trunc drops a unit; a remainder reaching
/// the divisor is what catches that.
/// An operand reads as the integer it stands for, as floor and trunc read it.
/// Truncated division of integers: cpp_int's own, both parts in one division.
inline DivRem<BigInt> trunc_div(const BigInt &dividend, const BigInt &divisor) {
    DivRem<BigInt> out;
    boost::multiprecision::divide_qr(dividend, divisor, out.quot, out.rem);
    return out;
}

inline DivRem<BigReal> trunc_div(const BigReal &dividend, const BigReal &divisor) {
    using boost::multiprecision::abs;
    using boost::multiprecision::trunc;
    const BigReal a = snap_integer(dividend);
    const BigReal b = snap_integer(divisor);
    BigReal q = trunc(checked_div(a, b));
    BigReal r = a - q * b;
    if (abs(r) >= abs(b)) {
        const BigReal step = ((a < 0) == (b < 0)) ? 1 : -1;
        q += step;
        r -= step * b;
    }
    return {std::move(q), std::move(r)};
}

inline void require_nonzero(Calculator::Complex x) {
    require(!(x.real() == 0.0 && x.imag() == 0.0));
}

inline void require_nonzero(const BigComplex &x) {
    using boost::multiprecision::backends::eval_is_zero;
    const auto &re = x.backend().real_data();
    const auto &im = x.backend().imag_data();
    require(!(eval_is_zero(re) && eval_is_zero(im)));
}

inline bool nonneg_or_zero(long long n, long long k) {
    if (n < 0 || k < 0) {
        math_error();
    }
    return n >= k;
}

/// Safe bits for signed int64 overflow estimation.
inline constexpr double kInt64SafeBits = 62.0;

/// Whether base^exp, or base's degree-th root to exp, would overflow int64 for Rational pow.
inline bool rational_pow_overflows(const Rational &base, long long exp, long long degree = 1) {
    const double abs_exp = std::fabs(static_cast<double>(exp));
    // The bound is scaled, not the exponent divided: 8 at 62/3 sits on it exactly, as 2^62 does.
    const double bound = kInt64SafeBits * static_cast<double>(degree);
    if (abs_exp <= static_cast<double>(degree))
        return false;
    auto check = [abs_exp, bound](std::int64_t val) -> bool {
        if (val == 0 || val == 1 || val == -1)
            return false;
        double log2_abs = std::log2(std::abs(static_cast<double>(val)));
        return log2_abs * abs_exp >= bound;
    };
    return check(base.numerator()) || check(base.denominator());
}

/// Check whether dividing a Rational by a nonzero integer divisor would overflow int64.
/// boost::rational's operator/= reduces gcd(numerator, divisor) first, so the result denominator
/// is denominator * (divisor / gcd); a large denominator with a numerator coprime to divisor can
/// push that product past INT64_MAX with no bound check of its own. Declining is the right call:
/// nothing about the input is invalid, there is just no exact quotient to report.
inline bool rational_div_overflows(const Rational &a, std::int64_t divisor) {
    // Precondition, not a case this handles: divisor == 0 would make factor 0 below and the
    // next division divide by zero, so callers must not pass it.
    require_nonzero(divisor);
    // std::gcd takes the argument's absolute value internally, which is UB at INT64_MIN
    // (libstdc++ asserts and aborts); declining here is the correct answer anyway, since
    // there is no exact quotient path for a numerator this size.
    if (a.numerator() == (std::numeric_limits<std::int64_t>::min)())
        return true;
    const std::int64_t factor = divisor / std::gcd(a.numerator(), divisor);
    return a.denominator() > (std::numeric_limits<std::int64_t>::max)() / factor;
}

/// Whether folding t into the first quadrant (fold_half_turns) would overflow
/// int64: the reduction forms p in [0, 2*denominator) and then 2*p to find the quadrant, so
/// 2*p reaches up to 4*denominator - 2. A denominator past a quarter of int64's range cannot
/// take the plain int64 fold. Written as a division comparison, never a multiplication, since
/// multiplying denominator by 4 first is exactly the overflow this is checking for.
inline bool half_turn_fold_overflows(std::int64_t denominator) {
    return denominator > (std::numeric_limits<std::int64_t>::max)() / 4;
}

template <class T> struct HalfTurns {
    T sin;
    T cos;
};

/// p/q folded to a quarter turn: its quadrant, whether it is past the quadrant's middle, and
/// pi times its distance from the nearer quadrant edge, in [0, pi/4]. fold_to_quarter takes
/// an integer type wide enough for 2p < 4q. Casting num and 2q to T independently loses the
/// residual exactly when num is close to q, so the nearer of num and q - num is what gets cast.
template <class T> struct QuarterFold {
    std::int64_t quadrant;
    bool upper_half;
    T eps;
};
template <class T, class I> QuarterFold<T> fold_to_quarter(I p, const I &q) {
    // u = p/q mod 2 half turns, then quadrant = floor(2u) and num/2q = u - quadrant/2.
    const I two_q = 2 * q;
    p %= two_q;
    if (p < 0)
        p += two_q;
    const I quadrant = 2 * p / q;       // 0..3, since 0 <= 2p < 4q
    const I num = 2 * p - quadrant * q; // in [0, q)
    const bool upper_half = 2 * num > q;
    const I near = upper_half ? q - num : num;
    return {
        .quadrant = static_cast<std::int64_t>(quadrant),
        .upper_half = upper_half,
        .eps = boost::math::constants::pi<T>() * (static_cast<T>(near) / static_cast<T>(two_q))};
}

/// sin and cos past a quadrant's start, from the sine s and cosine k of the rest.
template <class T> HalfTurns<T> from_quadrant(std::int64_t quadrant, const T &s, const T &k) {
    return {
        .sin = quadrant == 0   ? s
               : quadrant == 1 ? k
               : quadrant == 2 ? T(-s)
                               : T(-k),
        .cos = quadrant == 0   ? k
               : quadrant == 1 ? T(-s)
               : quadrant == 2 ? T(-k)
                               : s};
}

inline constexpr double kDegreesPerHalfTurn = 180.0;
inline constexpr double kGradsPerHalfTurn = 200.0;
inline constexpr double kDegreesPerFullTurn = 2.0 * kDegreesPerHalfTurn;
inline constexpr double kGradsPerFullTurn = 2.0 * kGradsPerHalfTurn;

/// A full turn in the argument's own unit, or 0 when the unit has no exact one.
constexpr double turn_of(Calculator::AngleUnit unit) noexcept {
    switch (unit) {
    case Calculator::AngleUnit::DEG:
        return kDegreesPerFullTurn;
    case Calculator::AngleUnit::GRAD:
        return kGradsPerFullTurn;
    case Calculator::AngleUnit::RAD:
    default:
        return 0.0;
    }
}

/// One trig function of a sine and cosine pair; tan at a zero cosine is a pole.
template <class T> T trig_of(Calculator::TrigFn fn, const HalfTurns<T> &h) {
    switch (fn) {
    case Calculator::TrigFn::Sin:
        return h.sin;
    case Calculator::TrigFn::Cos:
        return h.cos;
    case Calculator::TrigFn::Tan:
        break;
    }
    require(h.cos != 0);
    return T(h.sin / h.cos);
}

inline BigComplex big_complex(const BigReal &re, const BigReal &im) {
    return BigComplex(
        tcalc::detail::BigComplexComponent(re), tcalc::detail::BigComplexComponent(im));
}

/// sin and cos of pi*t from its quarter-turn fold. int64 is the path taken and int256_t the
/// fallback where the fold would overflow int64, because a wide-rational route measured 3.3x
/// an int64 one.
template <class T> HalfTurns<T> fold_half_turns(const Rational &t) {
    using boost::multiprecision::int256_t;
    const auto [quadrant, upper_half, eps] =
        half_turn_fold_overflows(t.denominator())
            ? fold_to_quarter<T, int256_t>(int256_t(t.numerator()), int256_t(t.denominator()))
            : fold_to_quarter<T, std::int64_t>(t.numerator(), t.denominator());
    using std::cos;
    using std::sin;
    const T s0 = sin(eps);
    const T c0 = cos(eps);
    // Within a quadrant, sine and cosine are these swapped and sign-changed at the edges; the
    // upper_half swap is the same identity applied a second time, at the finer pi/4 boundary.
    const T s = upper_half ? c0 : s0;
    const T k = upper_half ? s0 : c0;
    return from_quadrant(quadrant, s, k);
}

/// sin and cos of a radian argument past Boost's line (#260), reduced modulo pi/2 in a binary
/// type wide enough for its integer part, the rest in BigReal. An integer, never 0 (msb), is read
/// whole; a BigReal below 10^72 is held whole.
HalfTurns<BigReal> wide_sin_cos(const boost::multiprecision::cpp_int &n);
HalfTurns<BigReal> wide_sin_cos(const BigReal &x);

/// floor(m^(1/q)) for m >= 2, q >= 2, over exact big integers. Only a floor estimate; the
/// caller is what verifies r^q == m. Boost has an exact integer square root but no general
/// integer n-th root, so q == 2 uses that directly and larger q falls to Newton, the same
/// method GMP's mpz_root uses internally. Returns 1 when q exceeds m's bit length: any r >= 2
/// already overshoots there (2^q > m), so no Newton run can help.
/// See: https://en.wikipedia.org/wiki/Nth_root_algorithm
inline boost::multiprecision::cpp_int
integer_root_floor(const boost::multiprecision::cpp_int &m, long long q) {
    using boost::multiprecision::cpp_int;
    const auto bits = static_cast<long long>(boost::multiprecision::msb(m)) + 1;
    if (q > bits)
        return 1;
    if (q == kSquare)
        return boost::multiprecision::sqrt(m);
    // Newton for the integer q-th root, quadratic convergence from an overestimate:
    // r_{k+1} = ((q-1) r_k + m / r_k^(q-1)) / q.
    const auto qu = static_cast<unsigned>(q); // q <= bits here, so this always fits
    cpp_int r = 1;
    r <<= static_cast<unsigned>((bits + q - 1) / q); // 2^ceil(bits/q) >= the true root
    while (true) {
        const cpp_int next = ((q - 1) * r + m / boost::multiprecision::pow(r, qu - 1)) / q;
        if (next >= r)
            return r;
        r = next;
    }
}

/// Try to compute the exact integer q-th root of val (q >= 1).
/// Returns nullopt if val^(1/q) is not an exact integer: an irrational magnitude, or an even
/// root of a negative value. The verification is on the *signed* value, so (-4)^(1/2) declines
/// while (-8)^(1/3) is -2.
///
/// Templated on the integer type, with the arithmetic done in arbitrary precision, so one body
/// serves both the int64 (Rational) and the cpp_int (closed-form) callers: a double
/// approximation of the root cannot decide rootness once the value passes double's precision
/// (pow(8.0, 1.0/3.0) is 1.9999999999999998) or its range.
template <class Int> std::optional<Int> exact_int_root(const Int &val, long long q) {
    using boost::multiprecision::cpp_int;
    if (q <= 0)
        return std::nullopt;
    if (q == 1)
        return val;
    // Binds directly for a cpp_int caller; for an int64 one it lifetime-extends the converted
    // temporary. Either way no copy of an already-big value.
    const cpp_int &v = val;
    if (v == 0 || v == 1)
        return val; // 0^(1/q) = 0, 1^(1/q) = 1
    if (v == -1)
        return (q % kParityModulus != 0) ? std::optional<Int>(val) : std::nullopt;
    const bool negative = v < 0;
    if (negative && (q % kParityModulus == 0))
        return std::nullopt;
    const cpp_int mag = boost::multiprecision::abs(v);
    const cpp_int r = integer_root_floor(mag, q);
    if (r < 2)
        return std::nullopt; // mag > 1 here, so a floor root of 1 cannot be exact
    // r >= 2 implies 2^q <= r^q <= mag, so q is bounded by mag's bit length and the cast fits.
    if (boost::multiprecision::pow(r, static_cast<unsigned>(q)) != mag)
        return std::nullopt;
    return static_cast<Int>(negative ? -r : r);
}

/// Numerator/denominator of a rational value: Rational exposes member accessors, boost's
/// cpp_rational needs its free boost::multiprecision::numerator/denominator. These two
/// overloads bridge that so exact_rational_root can be written once, templated over both,
/// instead of once per accessor style.
inline std::pair<std::int64_t, std::int64_t> rational_parts(const Rational &r) {
    return {r.numerator(), r.denominator()};
}
inline std::pair<boost::multiprecision::cpp_int, boost::multiprecision::cpp_int>
rational_parts(const boost::multiprecision::cpp_rational &r) {
    return {boost::multiprecision::numerator(r), boost::multiprecision::denominator(r)};
}

/// Exact q-th root of a rational c (Rational or boost's cpp_rational), or nullopt when it does
/// not exist. Numerator and denominator are rooted separately by exact_int_root and recombined;
/// every guard that matters (q <= 0, q == 1, the 0/1/-1 cases, an even root of a negative value)
/// already lives inside exact_int_root, so this adds none of its own. The verification is on
/// each part's *signed* value, so (-4)^(1/2) declines while (-8)^(1/3) is -2.
template <class R> std::optional<R> exact_rational_root(const R &c, long long q) {
    const auto [num, den] = rational_parts(c);
    const auto nr = exact_int_root(num, q);
    const auto dr = exact_int_root(den, q);
    if (!nr || !dr)
        return std::nullopt;
    return R(*nr, *dr);
}

/// The k with base^k == value, or nullopt. Repeated multiplication on cpp_int: k is bounded by
/// value's bit length, so the loop is short and every step is exact.
template <class Int> std::optional<long long> exact_int_log(const Int &value, const Int &base) {
    using boost::multiprecision::cpp_int;
    const cpp_int &v = value;
    const cpp_int &b = base;
    // A base of 0 or 1 never grows, so the loop below would not terminate. Measured: a zero or
    // negative value already falls out as nullopt on its own and needs no guard.
    if (b <= 1)
        return std::nullopt;
    // b^0 == 1 for every base, and the loop starts at b^1, so it cannot reach this on its own.
    if (v == 1)
        return 0;
    cpp_int acc = b;
    long long k = 1;
    while (acc < v) {
        acc *= b;
        ++k;
    }
    return acc == v ? std::optional<long long>(k) : std::nullopt;
}

/// The k with base^k == value for a fraction, or nullopt. Both are in lowest terms, so the
/// equality splits into vn == bn^k and vd == bd^k, and a negative k asks the same of the
/// inverted base, which is what makes log_{1/2}(8) exactly -3. A base half of 1 is 1 at every
/// k, so it fixes nothing: k comes from the half that grows, and the pair is verified after.
template <class R> std::optional<long long> exact_rational_log(const R &value, const R &base) {
    using boost::multiprecision::cpp_int;
    const auto [vn, vd] = rational_parts(value);
    const auto [bn, bd] = rational_parts(base);
    for (const long long sign : {1LL, -1LL}) {
        const cpp_int n = sign > 0 ? cpp_int(bn) : cpp_int(bd);
        const cpp_int d = sign > 0 ? cpp_int(bd) : cpp_int(bn);
        const auto k = n > 1 ? exact_int_log(cpp_int(vn), n) : exact_int_log(cpp_int(vd), d);
        if (!k)
            continue;
        const auto e = static_cast<unsigned>(*k);
        if (boost::multiprecision::pow(n, e) == vn && boost::multiprecision::pow(d, e) == vd)
            return sign * *k;
    }
    return std::nullopt;
}

/// ln|x| (x != 0) from the exact parts, which the cast would round: log1p of (|n| - d)/d near 1.
inline long double log_fraction(const Rational &x) {
    const std::int64_t n = x.numerator();
    const std::int64_t d = x.denominator();
    // |n| - d and |n|; -n overflows at -2^63.
    const auto [diff, magnitude] = n > 0 ? std::pair{n - d, static_cast<long double>(n)}
                                         : std::pair{-(n + d), -static_cast<long double>(n)};
    const bool in_band = diff >= 0 ? diff <= d : -diff <= diff + d;
    const auto ld = static_cast<long double>(d);
    if (in_band)
        return std::log1p(static_cast<long double>(diff) / ld);
    return std::log(magnitude / ld);
}

/// Try to compute base^exp as an exact Rational.
/// Returns nullopt if the result is not exactly representable:
///   - integer exp: int64 overflow
///   - fractional exp (p/q): base is not a perfect q-th power, or the root's
///     p-th power overflows
/// Caller is expected to fall back to double / BigReal.
inline std::optional<Rational>
try_rational_pow(const Calculator &calc, const Rational &base, const Rational &exp) {
    const long long p = exp.numerator();
    const long long q = exp.denominator();

    // Integer exponent.
    if (q == 1) {
        if (rational_pow_overflows(base, p))
            return std::nullopt;
        return calc.pow(base, exp);
    }

    // p/q is in lowest terms, so base^p is a perfect q-th power exactly when base is; the
    // root goes first, since base^p can overflow where the root's power fits ((-2^63)^(-1/3)).
    const auto root = exact_rational_root(base, q);
    if (!root || rational_pow_overflows(*root, p))
        return std::nullopt;
    return calc.pow(*root, Rational(p));
}

/// Wide rational for overflow-safe add/sub/mul/div: int64 arithmetic on
/// boost::rational wraps silently on overflow instead of reporting it, so the
/// four basic ops compute here, then narrow back and reject what does not fit.
using WideRational = boost::rational<boost::multiprecision::int256_t>;

inline WideRational widen(const Rational &r) {
    using boost::multiprecision::int256_t;
    return WideRational(int256_t(r.numerator()), int256_t(r.denominator()));
}

/// Reduced by boost::rational's own arithmetic; nullopt when either side of the
/// reduced fraction does not fit back into int64.
inline std::optional<Rational> narrow(const WideRational &w) {
    using boost::multiprecision::int256_t;
    constexpr auto kMax = std::numeric_limits<std::int64_t>::max();
    constexpr auto kMin = std::numeric_limits<std::int64_t>::min();
    const int256_t &num = w.numerator();
    const int256_t &den = w.denominator();
    if (num < int256_t(kMin) || num > int256_t(kMax) || den < int256_t(kMin) ||
        den > int256_t(kMax))
        return std::nullopt;
    return Rational(static_cast<std::int64_t>(num), static_cast<std::int64_t>(den));
}

/// Truncated division of exact operands: an exact quotient has no noise to snap or fix up.
inline DivRem<WideRational> trunc_div(const Rational &a, const Rational &b) {
    // Two integers divide in int64, which skips int256's gcd reductions; int64 min by -1 is the
    // one pair whose quotient leaves int64, and it traps.
    if (a.denominator() == 1 && b.denominator() == 1 &&
        !(a.numerator() == std::numeric_limits<std::int64_t>::min() && b.numerator() == -1))
        return {
            WideRational(a.numerator() / b.numerator()),
            WideRational(a.numerator() % b.numerator())};
    const WideRational x = widen(a);
    const WideRational y = widen(b);
    const WideRational q = x / y;
    // int256 division truncates toward zero, as the double and BigReal arms do.
    WideRational quot(q.numerator() / q.denominator());
    WideRational rem = x - y * quot;
    return {std::move(quot), std::move(rem)};
}

/// gcd and lcm past int64 (number_theory.cpp, #247) fold whole magnitudes in cpp_int.
using BigStep = boost::multiprecision::cpp_int (*)(
    const boost::multiprecision::cpp_int &, const boost::multiprecision::cpp_int &);

using ::kMaxIntBits;

/// base^exp within kMaxIntBits, for |base| >= 2 and exp >= 0. One whose lowest bits,
/// msb(|base|) * exp, are past the bound already is never built; any other is at most twice it.
inline std::optional<BigInt> power_within_int_bound(const BigInt &base, const BigInt &exp) {
    const auto bits = boost::multiprecision::msb(boost::multiprecision::abs(base));
    if (BigInt(bits) * exp > kMaxIntBits)
        return std::nullopt;
    BigInt power = boost::multiprecision::pow(base, exp.convert_to<unsigned>());
    if (tcalc::past_int_bound(power))
        return std::nullopt;
    return power;
}

/// C(n, k), built incrementally in exact BigInt: C(n, i + 1) = C(n, i) (n - i) / (i + 1).
/// See: https://en.wikipedia.org/wiki/Binomial_coefficient
inline BigInt binom(long long n, long long k) {
    BigInt r = 1;
    for (long long i = 0; i < k; ++i)
        r = r * (n - i) / (i + 1);
    return r;
}

/// Below this many factors one loop beats splitting them: 100! took 0.40 us at 32, 0.53 at 8.
/// A leaf of int64 factors stays under 32 * 63 bits, far within kMaxIntBits.
inline constexpr std::int64_t kProductLeafSpan = 32;

/// lo * (lo + 1) * ... * hi, split in halves so each product joins two of a size: one factor at a
/// time, 1754! took 3.5 times as long. Nullopt once a part passes kMaxIntBits; the rest is never
/// built.
inline std::optional<BigInt> product_within(std::int64_t lo, std::int64_t hi) {
    if (hi - lo < kProductLeafSpan) {
        BigInt product = 1;
        for (std::int64_t i = lo; i <= hi; ++i)
            product *= i;
        return product;
    }
    const std::int64_t mid = lo + (hi - lo) / 2;
    const auto left = product_within(lo, mid);
    if (!left)
        return std::nullopt;
    const auto right = product_within(mid + 1, hi);
    if (!right)
        return std::nullopt;
    BigInt product = *left * *right;
    if (tcalc::past_int_bound(product))
        return std::nullopt;
    return product;
}

/// n!, or nullopt below zero and past kMaxIntBits.
inline std::optional<BigInt> factorial_within(std::int64_t n) {
    if (n < 0)
        return std::nullopt;
    return product_within(2, n);
}

/// BigReal holds 73 digits, so from 10^72 a whole BigReal may be a rounded one, and an op that
/// reads its lowest digits (gcd, mod, an angle's turns) gets a wrong number, not a rounded one
/// (2^{265} loses its last 7 digits).
inline constexpr int kExactBigDigits = 72;

/// |x| of a finite, whole x, read from the digits BigReal holds.
boost::multiprecision::cpp_int whole_of(const BigReal &x);
/// |x| of an x that is whole at the digits BigReal's arithmetic is right to, or nullopt.
std::optional<boost::multiprecision::cpp_int> whole_magnitude(const BigReal &x);
/// |x| at or past 10^kExactBigDigits (an infinity too): a BigReal there may be a rounded integer,
/// an integer built exactly is one BigReal would round.
template <class T> bool past_exact_digits(const T &x) {
    static const T kRoundedFrom = boost::multiprecision::pow(T(kDecimalBase), kExactBigDigits);
    return T(boost::multiprecision::abs(x)) >= kRoundedFrom;
}

/// |v| as uint64, where INT64_MIN has its magnitude too.
std::uint64_t magnitude(std::int64_t v);
/// A whole magnitude: an Int64, a BigInt, a whole double, or a whole BigReal below 10^72, from
/// where a BigReal's 73 digits may be a rounded integer. A BigReal past it throws
/// kNeedsMultiprecision, a value that is not whole integers_only(name).
boost::multiprecision::cpp_int whole_operand(std::int64_t v, const char *name);
boost::multiprecision::cpp_int whole_operand(const BigInt &n, const char *name);
boost::multiprecision::cpp_int whole_operand(double d, const char *name);
boost::multiprecision::cpp_int whole_operand(const BigReal &b, const char *name);
boost::multiprecision::cpp_int whole_operand(const Rational &r, const char *name);

/// The whole magnitude of a kernel item or an evaluated value: whole_operand on the arms that
/// have one, integers_only on the rest (a complex number, a collection).
template <class Variant>
boost::multiprecision::cpp_int int_operand(const Variant &v, const char *name) {
    return std::visit(
        [name](const auto &x) -> boost::multiprecision::cpp_int {
            if constexpr (requires { whole_operand(x, name); })
                return whole_operand(x, name);
            else
                throw CalculatorError(tcalc::errmsg::integers_only(name).c_str());
        },
        v);
}
/// Named functions, not mp::gcd itself: a function template does not convert to a BigStep.
boost::multiprecision::cpp_int
gcd_of(const boost::multiprecision::cpp_int &a, const boost::multiprecision::cpp_int &b);
/// Past kMaxIntBits it stops growing and item_of refuses it; a 0 still makes it 0.
boost::multiprecision::cpp_int
lcm_of(const boost::multiprecision::cpp_int &a, const boost::multiprecision::cpp_int &b);

/// The fold so far (the step's identity before any other argument) with m^e, an integer past
/// kMaxIntBits that is never built.
using PowerStep = boost::multiprecision::cpp_int (*)(
    const boost::multiprecision::cpp_int &, std::uint64_t, std::uint64_t);
/// Read modulo the fold: powm never builds m^e. Alone or beside 0 the gcd is m^e itself, which
/// needs multiprecision mode.
boost::multiprecision::cpp_int
gcd_power(const boost::multiprecision::cpp_int &acc, std::uint64_t m, std::uint64_t e);
/// A multiple of m^e, so past kMaxIntBits too, unless the fold is 0.
boost::multiprecision::cpp_int
lcm_power(const boost::multiprecision::cpp_int &acc, std::uint64_t m, std::uint64_t e);
/// An Int64 when it fits, else the BigInt; past kMaxIntBits it throws kNeedsMultiprecision.
CollectionItem item_of(const boost::multiprecision::cpp_int &n);

} // namespace calc_detail
