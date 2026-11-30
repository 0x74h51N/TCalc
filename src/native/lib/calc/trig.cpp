/*
 * TCalc - High-performance native scientific calculator
 * Copyright (C) 2025 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "calc/pub/calculator.hpp"
#include "calc/internal/helpers.hpp"
#include "value.hpp"

#include <array>
#include <cmath>
#include <complex>

#include <boost/math/constants/constants.hpp>
#include <boost/math/special_functions/acosh.hpp>
#include <boost/math/special_functions/asinh.hpp>
#include <boost/math/special_functions/atanh.hpp>
#include <boost/math/special_functions/log1p.hpp>
#include <boost/multiprecision/cpp_bin_float.hpp>
#include <boost/multiprecision/cpp_complex.hpp>
#include <boost/multiprecision/cpp_dec_float.hpp>

namespace {

constexpr double kDegreesPerHalfTurn = 180.0;
constexpr double kGradsPerHalfTurn = 200.0;
constexpr double kDegreesPerFullTurn = 2.0 * kDegreesPerHalfTurn;
constexpr double kGradsPerFullTurn = 2.0 * kGradsPerHalfTurn;

constexpr double radians_factor(Calculator::AngleUnit unit) noexcept {
    constexpr double pi = boost::math::constants::pi<double>();
    switch (unit) {
    case Calculator::AngleUnit::DEG:
        return pi / kDegreesPerHalfTurn;
    case Calculator::AngleUnit::GRAD:
        return pi / kGradsPerHalfTurn;
    case Calculator::AngleUnit::RAD:
    default:
        return 1.0;
    }
}

constexpr double from_radians_factor(Calculator::AngleUnit unit) noexcept {
    constexpr double pi = boost::math::constants::pi<double>();
    switch (unit) {
    case Calculator::AngleUnit::DEG:
        return kDegreesPerHalfTurn / pi;
    case Calculator::AngleUnit::GRAD:
        return kGradsPerHalfTurn / pi;
    case Calculator::AngleUnit::RAD:
    default:
        return 1.0;
    }
}

// A full turn in the argument's own unit, or 0 when the unit has no exact one.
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

// Reduce modulo a full turn before to_radians scales by an inexact factor. Exact in degrees and
// grads (360 and 400 are exact doubles, fmod is exact for finite operands), so nothing is lost.
// Radians have no exact turn to reduce against, and their conversion factor is 1, so no product
// is formed and there is nothing to fix.
inline double reduce_turn(double x, Calculator::AngleUnit unit) noexcept {
    const double turn = turn_of(unit);
    return turn == 0.0 ? x : std::fmod(x, turn);
}

template <typename T> inline T to_radians(T x, Calculator::AngleUnit unit) noexcept {
    return x * radians_factor(unit);
}

template <typename T> inline T from_radians(T x, Calculator::AngleUnit unit) noexcept {
    return x * from_radians_factor(unit);
}

inline BigReal radians_factor_big(Calculator::AngleUnit unit) {
    const BigReal &pi = boost::math::constants::pi<BigReal>();
    switch (unit) {
    case Calculator::AngleUnit::DEG:
        return pi / BigReal(kDegreesPerHalfTurn);
    case Calculator::AngleUnit::GRAD:
        return pi / BigReal(kGradsPerHalfTurn);
    case Calculator::AngleUnit::RAD:
    default:
        return BigReal(1);
    }
}

inline BigReal from_radians_factor_big(Calculator::AngleUnit unit) {
    const BigReal &pi = boost::math::constants::pi<BigReal>();
    switch (unit) {
    case Calculator::AngleUnit::DEG:
        return BigReal(kDegreesPerHalfTurn) / pi;
    case Calculator::AngleUnit::GRAD:
        return BigReal(kGradsPerHalfTurn) / pi;
    case Calculator::AngleUnit::RAD:
    default:
        return BigReal(1);
    }
}

inline BigReal to_radians(const BigReal &x, Calculator::AngleUnit unit) noexcept {
    return x * radians_factor_big(unit);
}

inline BigReal from_radians(const BigReal &x, Calculator::AngleUnit unit) noexcept {
    return x * from_radians_factor_big(unit);
}

inline tcalc::detail::BigComplexComponent radians_factor_bigcx(Calculator::AngleUnit unit) {
    using BF = tcalc::detail::BigComplexComponent;
    const BF &pi = boost::math::constants::pi<BF>();
    switch (unit) {
    case Calculator::AngleUnit::DEG:
        return pi / BF(kDegreesPerHalfTurn);
    case Calculator::AngleUnit::GRAD:
        return pi / BF(kGradsPerHalfTurn);
    case Calculator::AngleUnit::RAD:
    default:
        return BF(1);
    }
}

inline tcalc::detail::BigComplexComponent from_radians_factor_bigcx(Calculator::AngleUnit unit) {
    using BF = tcalc::detail::BigComplexComponent;
    const BF &pi = boost::math::constants::pi<BF>();
    switch (unit) {
    case Calculator::AngleUnit::DEG:
        return BF(kDegreesPerHalfTurn) / pi;
    case Calculator::AngleUnit::GRAD:
        return BF(kGradsPerHalfTurn) / pi;
    case Calculator::AngleUnit::RAD:
    default:
        return BF(1);
    }
}

// Each part is scaled alone: a complex product turns `0+inf·i` (atan(i)) into `nan+inf·i`.
inline BigComplex scale_parts(const BigComplex &x, const tcalc::detail::BigComplexComponent &f) {
    return BigComplex(x.real() * f, x.imag() * f);
}

inline BigComplex to_radians(const BigComplex &x, Calculator::AngleUnit unit) {
    return scale_parts(x, radians_factor_bigcx(unit));
}

inline BigComplex from_radians(const BigComplex &x, Calculator::AngleUnit unit) {
    return scale_parts(x, from_radians_factor_bigcx(unit));
}

inline BigComplex big_complex(const BigReal &re, const BigReal &im) {
    return BigComplex(
        tcalc::detail::BigComplexComponent(re), tcalc::detail::BigComplexComponent(im));
}

// Boost.Math's default policy throws on an infinite result or a nan argument, where
// Boost.Multiprecision's own functions give inf and nan (`asinh(exp(3^{40}))` reached Python as
// a raw OverflowError; a nan BigComplex aborted the smoke run), so they are values here too.
using BigMathAsValues = boost::math::policies::policy<
    boost::math::policies::overflow_error<boost::math::policies::ignore_error>,
    boost::math::policies::domain_error<boost::math::policies::ignore_error>>;

// Boost's BigComplex inverse functions are textbook formulas that cancel for a large or a
// negative real part (`asin(1e30+i)` is nan+infi). These are Kahan's, from "Branch Cuts for
// Complex Elementary Functions", measured to 49 digits where Boost keeps none
// (findings/bigreal-domain.md). All in radians.
using Part = tcalc::detail::BigComplexComponent;

BigComplex kahan_asin(const BigComplex &z) {
    const Part &x = z.real();
    const Part &y = z.imag();
    const BigComplex xi = boost::multiprecision::sqrt(BigComplex(1 - x, -y));
    const BigComplex eta = boost::multiprecision::sqrt(BigComplex(1 + x, y));
    return BigComplex(
        boost::multiprecision::atan2(x, (xi * eta).real()),
        boost::math::asinh((boost::multiprecision::conj(xi) * eta).imag(), BigMathAsValues{}));
}

BigComplex kahan_acos(const BigComplex &z) {
    const Part &x = z.real();
    const Part &y = z.imag();
    const BigComplex xi = boost::multiprecision::sqrt(BigComplex(1 - x, -y));
    const BigComplex eta = boost::multiprecision::sqrt(BigComplex(1 + x, y));
    return BigComplex(
        2 * boost::multiprecision::atan2(xi.real(), eta.real()),
        boost::math::asinh((boost::multiprecision::conj(eta) * xi).imag(), BigMathAsValues{}));
}

BigComplex kahan_acosh(const BigComplex &z) {
    const Part &x = z.real();
    const Part &y = z.imag();
    const BigComplex xi = boost::multiprecision::sqrt(BigComplex(x - 1, y));
    const BigComplex eta = boost::multiprecision::sqrt(BigComplex(x + 1, y));
    return BigComplex(
        boost::math::asinh((boost::multiprecision::conj(xi) * eta).real(), BigMathAsValues{}),
        2 * boost::multiprecision::atan2(xi.imag(), eta.real()));
}

BigComplex kahan_atanh(const BigComplex &z) {
    const Part &x = z.real();
    const Part &y = z.imag();
    const Part ax = boost::multiprecision::abs(x);
    const Part re =
        boost::math::log1p(4 * ax / ((1 - ax) * (1 - ax) + y * y), BigMathAsValues{}) / 4;
    return BigComplex(
        x < 0 ? Part(-re) : re, boost::multiprecision::atan2(2 * y, (1 - x) * (1 + x) - y * y) / 2);
}

// Niven's theorem as a table: at a rational multiple of pi the only rational values are
// 0, +-1/2, +-1. Sine and cosine land on them at the twelfths of a turn, tangent at the
// quarters. Entries are doubled so 2 is 1 and 1 is 1/2; kNoExact marks an irrational step.
//
// See: https://en.wikipedia.org/wiki/Niven%27s_theorem
constexpr std::int8_t kNoExact = 127;
constexpr std::int8_t kTanPole = 126;
constexpr std::array<std::int8_t, 12> kSinHalves{
    0, 1, kNoExact, 2, kNoExact, 1, 0, -1, kNoExact, -2, kNoExact, -1};
constexpr std::array<std::int8_t, 12> kCosHalves{
    2, kNoExact, 1, 0, -1, kNoExact, -2, kNoExact, -1, 0, 1, kNoExact};
constexpr std::array<std::int8_t, 4> kTanHalves{0, 2, kTanPole, -2};

} // namespace

// unit is DEG or GRAD: a radian argument's exact case (zero) is resolved by the caller before
// this is ever reached, via the pi-coefficient test in scalar_half_turns, not this conversion.
std::optional<Rational> Calculator::half_turns(const Rational &a, AngleUnit unit) const {
    const auto half = static_cast<std::int64_t>(turn_of(unit) / 2.0); // 180 or 200
    // A denominator coprime to half can overflow int64 once boost multiplies it by half; decline
    // rather than divide into undefined behaviour.
    if (calc_detail::rational_div_overflows(a, half))
        return std::nullopt;
    return Rational(a.frac / boost::rational<std::int64_t>(half));
}

std::optional<Rational> Calculator::exact_half_turns(TrigFn fn, const Rational &t) const {
    const bool is_tan = fn == TrigFn::Tan;
    // t is in half turns, so a step is 1/6 of one for sine and cosine, 1/4 for tangent, and t
    // is on the grid only when its denominator divides that.
    const std::int64_t grid = is_tan ? 4 : 6;
    const std::int64_t period = is_tan ? 4 : 12;
    if (grid % t.denominator() != 0)
        return std::nullopt;
    // Which step t lands on, brought into one period. The modulo before the multiply is what
    // keeps the product small whatever the numerator was.
    std::int64_t k = t.numerator() % period * (grid / t.denominator()) % period;
    if (k < 0)
        k += period;
    const auto idx = static_cast<std::size_t>(k);
    const std::int8_t halves =
        is_tan ? kTanHalves[idx] : (fn == TrigFn::Sin ? kSinHalves[idx] : kCosHalves[idx]);
    if (halves == kTanPole)
        calc_detail::math_error();
    return halves == kNoExact ? std::nullopt : std::optional<Rational>(Rational(halves, 2));
}

double Calculator::real_half_turns(TrigFn fn, const Rational &t) const {
    const auto [sin_v, cos_v] = calc_detail::fold_half_turns<double>(t);
    switch (fn) {
    case TrigFn::Sin:
        return sin_v;
    case TrigFn::Cos:
        return cos_v;
    case TrigFn::Tan:
        break;
    }
    if (cos_v == 0.0)
        calc_detail::math_error();
    return sin_v / cos_v;
}

double Calculator::angle_to_radians(double a, AngleUnit unit) const {
    return to_radians(a, unit);
}

Calculator::Complex Calculator::polar(double a, AngleUnit unit) const {
    const double t = to_radians(a, unit);
    return std::polar(1.0, t);
}

Calculator::Complex Calculator::polar(Complex a, AngleUnit unit) const {
    const Complex t = to_radians(a, unit);
    return std::exp(Complex(0.0, 1.0) * t);
}

BigComplex Calculator::polar(const BigReal &a, AngleUnit unit) const {
    const BigReal t = to_radians(a, unit);
    return big_complex(boost::multiprecision::cos(t), boost::multiprecision::sin(t));
}

BigComplex Calculator::polar(const BigComplex &a, AngleUnit unit) const {
    const BigComplex i(0, 1);
    return boost::multiprecision::exp(i * to_radians(a, unit));
}

double Calculator::sin(double a, AngleUnit unit) const {
    return std::sin(to_radians(reduce_turn(a, unit), unit));
}
double Calculator::cos(double a, AngleUnit unit) const {
    return std::cos(to_radians(reduce_turn(a, unit), unit));
}
double Calculator::tan(double a, AngleUnit unit) const {
    const double r = reduce_turn(a, unit);
    const double half = turn_of(unit) / 2.0;
    if (half != 0.0) {
        // An odd quarter turn is a pole. Comparing exactly is sound here and only here: in
        // degrees and grads the quarter turn is an exact double, so a value either is one or is
        // not, and there is no epsilon to choose.
        const double m = std::fmod(r, half);
        const double quarter = half / 2.0; // a quarter turn, the pole
        if (m == quarter || m == -quarter)
            calc_detail::math_error();
    }
    return std::tan(to_radians(r, unit));
}

Calculator::Complex Calculator::sin(Complex a, AngleUnit unit) const {
    return std::sin(to_radians(a, unit));
}
Calculator::Complex Calculator::cos(Complex a, AngleUnit unit) const {
    return std::cos(to_radians(a, unit));
}
Calculator::Complex Calculator::tan(Complex a, AngleUnit unit) const {
    return std::tan(to_radians(a, unit));
}

BigReal Calculator::sin(const BigReal &a, AngleUnit unit) const {
    return boost::multiprecision::sin(to_radians(a, unit));
}
BigReal Calculator::cos(const BigReal &a, AngleUnit unit) const {
    return boost::multiprecision::cos(to_radians(a, unit));
}
BigReal Calculator::tan(const BigReal &a, AngleUnit unit) const {
    return boost::multiprecision::tan(to_radians(a, unit));
}

BigComplex Calculator::sin(const BigComplex &a, AngleUnit unit) const {
    return boost::multiprecision::sin(to_radians(a, unit));
}
BigComplex Calculator::cos(const BigComplex &a, AngleUnit unit) const {
    return boost::multiprecision::cos(to_radians(a, unit));
}
BigComplex Calculator::tan(const BigComplex &a, AngleUnit unit) const {
    return boost::multiprecision::tan(to_radians(a, unit));
}

double Calculator::sinh(double a) const {
    return std::sinh(a);
}
double Calculator::cosh(double a) const {
    return std::cosh(a);
}
double Calculator::tanh(double a) const {
    return std::tanh(a);
}

Calculator::Complex Calculator::sinh(Complex a) const {
    return std::sinh(a);
}
Calculator::Complex Calculator::cosh(Complex a) const {
    return std::cosh(a);
}
Calculator::Complex Calculator::tanh(Complex a) const {
    return std::tanh(a);
}

BigReal Calculator::sinh(const BigReal &a) const {
    return boost::multiprecision::sinh(a);
}
BigReal Calculator::cosh(const BigReal &a) const {
    return boost::multiprecision::cosh(a);
}
BigReal Calculator::tanh(const BigReal &a) const {
    return boost::multiprecision::tanh(a);
}

BigComplex Calculator::sinh(const BigComplex &a) const {
    return boost::multiprecision::sinh(a);
}
BigComplex Calculator::cosh(const BigComplex &a) const {
    return boost::multiprecision::cosh(a);
}
// Boost's own formula: its tanh_imp sets ±1 when the denominator is infinite but does not
// return, so `tanh(1e20+i)` came out nan.
BigComplex Calculator::tanh(const BigComplex &a) const {
    const Part t = boost::multiprecision::tan(a.imag());
    const Part s = boost::multiprecision::sinh(a.real());
    const Part b = (1 + t * t) * s;
    const Part d = 1 + b * s;
    if (boost::multiprecision::isinf(d))
        return BigComplex(Part(boost::multiprecision::sign(s)), Part(0));
    return BigComplex(boost::multiprecision::sqrt(1 + s * s) * b / d, t / d);
}

double Calculator::asin(double a, AngleUnit unit) const {
    return from_radians(std::asin(a), unit);
}
double Calculator::acos(double a, AngleUnit unit) const {
    return from_radians(std::acos(a), unit);
}
double Calculator::atan(double a, AngleUnit unit) const {
    return from_radians(std::atan(a), unit);
}

Calculator::Complex Calculator::asin(Complex a, AngleUnit unit) const {
    return from_radians(std::asin(a), unit);
}
Calculator::Complex Calculator::acos(Complex a, AngleUnit unit) const {
    return from_radians(std::acos(a), unit);
}
Calculator::Complex Calculator::atan(Complex a, AngleUnit unit) const {
    return from_radians(std::atan(a), unit);
}

BigReal Calculator::asin(const BigReal &a, AngleUnit unit) const {
    return from_radians(BigReal(boost::multiprecision::asin(a)), unit);
}
BigReal Calculator::acos(const BigReal &a, AngleUnit unit) const {
    return from_radians(BigReal(boost::multiprecision::acos(a)), unit);
}
BigReal Calculator::atan(const BigReal &a, AngleUnit unit) const {
    return from_radians(BigReal(boost::multiprecision::atan(a)), unit);
}

// On the branch cut (a zero imaginary part outside the real domain) Boost's BigComplex takes
// the lower side for asin and acos, and its atanh(1e400) real part loses every digit
// (findings/bigreal-domain.md). There each part comes from the BigReal functions, by the
// identities of the upper side the double arm takes.
BigComplex Calculator::asin(const BigComplex &a, AngleUnit unit) const {
    const BigReal x(a.real());
    if (a.imag() == 0 && boost::multiprecision::abs(x) > 1)
        return from_radians(
            big_complex(
                asin(BigReal(boost::multiprecision::sign(x)), AngleUnit::RAD),
                acosh(BigReal(boost::multiprecision::abs(x)))),
            unit);
    return from_radians(kahan_asin(a), unit);
}
BigComplex Calculator::acos(const BigComplex &a, AngleUnit unit) const {
    const BigReal x(a.real());
    if (a.imag() == 0 && boost::multiprecision::abs(x) > 1)
        return from_radians(
            big_complex(
                acos(BigReal(boost::multiprecision::sign(x)), AngleUnit::RAD),
                -acosh(BigReal(boost::multiprecision::abs(x)))),
            unit);
    return from_radians(kahan_acos(a), unit);
}
BigComplex Calculator::atan(const BigComplex &a, AngleUnit unit) const {
    // atan(z) = -i·atanh(iz)
    const BigComplex w = kahan_atanh(BigComplex(-a.imag(), a.real()));
    return from_radians(BigComplex(w.imag(), -w.real()), unit);
}

double Calculator::asinh(double a) const {
    return std::asinh(a);
}
double Calculator::acosh(double a) const {
    return std::acosh(a);
}
double Calculator::atanh(double a) const {
    return std::atanh(a);
}

Calculator::Complex Calculator::asinh(Complex a) const {
    return std::asinh(a);
}
Calculator::Complex Calculator::acosh(Complex a) const {
    return std::acosh(a);
}
Calculator::Complex Calculator::atanh(Complex a) const {
    return std::atanh(a);
}

// Boost.Multiprecision has no inverse hyperbolics; Boost.Math's are generic over the type.

BigReal Calculator::asinh(const BigReal &a) const {
    return boost::math::asinh(a, BigMathAsValues{});
}
BigReal Calculator::acosh(const BigReal &a) const {
    return boost::math::acosh(a, BigMathAsValues{});
}
BigReal Calculator::atanh(const BigReal &a) const {
    return boost::math::atanh(a, BigMathAsValues{});
}

BigComplex Calculator::asinh(const BigComplex &a) const {
    // On its cut, the imaginary axis past ±i, the double arm takes the right side.
    if (a.real() == 0 && boost::multiprecision::abs(a.imag()) > 1) {
        const BigReal y(a.imag());
        return big_complex(
            acosh(BigReal(boost::multiprecision::abs(y))),
            asin(BigReal(boost::multiprecision::sign(y)), AngleUnit::RAD));
    }
    // asinh(z) = -i·asin(iz)
    const BigComplex w = kahan_asin(BigComplex(-a.imag(), a.real()));
    return BigComplex(w.imag(), -w.real());
}
BigComplex Calculator::acosh(const BigComplex &a) const {
    const BigReal x(a.real());
    if (a.imag() == 0 && x < 1) {
        if (x < -1)
            return big_complex(
                acosh(BigReal(boost::multiprecision::abs(x))), acos(BigReal(-1), AngleUnit::RAD));
        return big_complex(BigReal(0), acos(x, AngleUnit::RAD));
    }
    return kahan_acosh(a);
}
BigComplex Calculator::atanh(const BigComplex &a) const {
    const BigReal x(a.real());
    if (a.imag() == 0 && boost::multiprecision::abs(x) > 1)
        return big_complex(atanh(BigReal(1) / x), asin(BigReal(1), AngleUnit::RAD));
    return kahan_atanh(a);
}
