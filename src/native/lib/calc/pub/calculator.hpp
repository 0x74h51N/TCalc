/*
 *
 *
 * TCalc is a native-powered scientific desktop calculator designed
 *  for high-performance, precision, and a superior user experience.
 *  Copyright (C) 2025 Tahsin Önemli
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <complex>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>
#include "calc/pub/errors.hpp"
#include "collection/collection.hpp"
#include "types.hpp"

using tcalc::Collection;
using tcalc::CollectionItem;

class Calculator {
  public:
    using Complex = ::Complex;

    enum class AngleUnit : std::uint8_t { DEG, RAD, GRAD };

    Calculator() = default;

    // Real ops
    double add(double a, double b) const { return a + b; }
    double sub(double a, double b) const { return a - b; }
    double mul(double a, double b) const { return a * b; }
    double div(double a, double b) const;
    long long intdiv(double a, double b) const;
    double mod(double a, double b) const;
    double pow(double a, long long b) const;
    double pow(double a, double b) const;
    double exp(double a) const;
    double sqrt(double a) const;
    double cbrt(double a) const;
    BigReal cbrt(const BigReal &a) const;
    double root(double a, double b) const;
    double trunc(double a) const;
    double floor(double a) const;
    double ceil(double a) const;

    // BigReal ops (real-only, extended range)
    BigReal add(const BigReal &a, const BigReal &b) const { return a + b; }
    BigReal sub(const BigReal &a, const BigReal &b) const { return a - b; }
    BigReal mul(const BigReal &a, const BigReal &b) const;
    BigReal div(const BigReal &a, const BigReal &b) const;
    BigReal pow(const BigReal &a, const BigReal &b) const;
    BigReal exp(const BigReal &a) const;
    BigReal intdiv(const BigReal &a, const BigReal &b) const;
    BigReal mod(const BigReal &a, const BigReal &b) const;
    BigReal sqrt(const BigReal &a) const;
    BigReal log(const BigReal &a) const;
    BigReal log(const BigReal &a, const BigReal &b) const;
    BigReal ln(const BigReal &a) const;
    BigReal root(const BigReal &a, const BigReal &b) const;
    BigReal trunc(const BigReal &a) const;
    BigReal floor(const BigReal &a) const;
    BigReal ceil(const BigReal &a) const;

    // BigInt ops: an exact integer, or a refusal that apply's catch takes to BigReal
    BigInt add(const BigInt &a, const BigInt &b) const { return a + b; }
    BigInt sub(const BigInt &a, const BigInt &b) const { return a - b; }
    BigInt mul(const BigInt &a, const BigInt &b) const { return a * b; }
    BigInt div(const BigInt &a, const BigInt &b) const;
    BigInt intdiv(const BigInt &a, const BigInt &b) const;
    BigInt mod(const BigInt &a, const BigInt &b) const;
    BigInt pow(const BigInt &base, const BigInt &exp) const;
    BigInt sqrt(const BigInt &a) const;
    BigInt cbrt(const BigInt &a) const;
    BigInt root(const BigInt &a, const BigInt &degree) const;
    BigInt log(const BigInt &a, const BigInt &base) const;
    BigInt trunc(const BigInt &a) const { return a; }
    BigInt floor(const BigInt &a) const { return a; }
    BigInt ceil(const BigInt &a) const { return a; }
    BigInt fact(const BigInt &a) const;
    BigInt gamma(const BigInt &a) const;

    // Complex ops
    Complex add(Complex a, Complex b) const { return a + b; }
    Complex sub(Complex a, Complex b) const { return a - b; }
    Complex mul(Complex a, Complex b) const { return a * b; }
    Complex div(Complex a, Complex b) const;
    Complex pow(Complex a, Complex b) const;
    Complex exp(Complex a) const;
    Complex sqrt(Complex a) const;
    Complex root(Complex a, Complex b) const;

    // Rational ops
    Rational add(const Rational &a, const Rational &b) const;
    Rational sub(const Rational &a, const Rational &b) const;
    Rational mul(const Rational &a, const Rational &b) const;
    Rational div(const Rational &a, const Rational &b) const;
    std::int64_t intdiv(const Rational &a, const Rational &b) const;
    Rational mod(const Rational &a, const Rational &b) const;
    Rational pow(const Rational &base, const Rational &exp) const;
    Rational sqrt(const Rational &a) const;
    Rational cbrt(const Rational &a) const;
    Rational root(const Rational &a, const Rational &b) const;
    Rational log(const Rational &a, const Rational &b) const;
    /// ln from the exact parts, which the cast would round; a negative is ln|a| + i*pi.
    std::variant<double, Complex> ln(const Rational &a) const;

    /// x^y for a power the exact kernel refused, within 1 ulp: x > 0, or x < 0 at an odd
    /// denominator of y, where the sign is (-1)^numerator.
    double real_power(const Rational &x, const Rational &y) const;
    /// The principal x^y for x < 0 at an even denominator of y, each part within 1 ulp.
    Complex principal_power(const Rational &x, const Rational &y) const;

    /// Which trigonometric function an exact half-turn lookup is for.
    enum class TrigFn : std::uint8_t { Sin, Cos, Tan };

    /// `a` degrees or grads as an exact number of half turns, so the angle is pi*t radians, or
    /// nullopt when it cannot be one. unit must be DEG or GRAD: a radian argument's own exact
    /// case (zero) is resolved by the caller directly, so RAD never reaches this. Kept here
    /// rather than in eval so the 180 and 200 per half turn live beside the conversion that
    /// already uses them.
    std::optional<Rational> half_turns(const Rational &a, AngleUnit unit) const;

    /// sin/cos/tan of pi*t when that value is rational, nullopt otherwise; raises at a tan pole.
    /// Deliberately not a Calculator arm: an arm can only decline by raising, and declining is
    /// the normal case here, at 1058 ns per throw against 5.7 ns for the sine itself.
    std::optional<Rational> exact_half_turns(TrigFn fn, const Rational &t) const;

    /// sin/cos/tan of pi*t numerically, with t folded into the first quadrant first so only a
    /// small product is formed. For a t that has no exact value but is still known exactly.
    double real_half_turns(TrigFn fn, const Rational &t) const;

    /// `a`, given in `unit`, as radians. Exposed so eval's periodic-trig closed form can convert
    /// an inexact phase (sampled in the caller's angle unit) to radians before combining it with
    /// an already-radian angle, without copying the pi/180 and pi/200 factors that belong here.
    double angle_to_radians(double a, AngleUnit unit) const;

    // BigComplex ops
    BigComplex add(const BigComplex &a, const BigComplex &b) const { return a + b; }
    BigComplex sub(const BigComplex &a, const BigComplex &b) const { return a - b; }
    BigComplex mul(const BigComplex &a, const BigComplex &b) const { return a * b; }
    BigComplex div(const BigComplex &a, const BigComplex &b) const;
    BigComplex pow(const BigComplex &a, const BigComplex &b) const;
    BigComplex exp(const BigComplex &a) const;
    BigComplex sqrt(const BigComplex &a) const;
    BigComplex root(const BigComplex &a, const BigComplex &b) const;
    BigComplex log(const BigComplex &a) const;
    BigComplex log(const BigComplex &a, const BigComplex &b) const;
    BigComplex ln(const BigComplex &a) const;

    // Polar (cis): cos(a) + i*sin(a) using selected angle unit
    Complex polar(double a, AngleUnit unit) const;
    Complex polar(Complex a, AngleUnit unit) const;
    BigComplex polar(const BigReal &a, AngleUnit unit) const;
    BigComplex polar(const BigInt &a, AngleUnit unit) const;
    BigComplex polar(const BigComplex &a, AngleUnit unit) const;

    // Trig ops
    double sin(double a, AngleUnit unit) const;
    double cos(double a, AngleUnit unit) const;
    double tan(double a, AngleUnit unit) const;

    Complex sin(Complex a, AngleUnit unit) const;
    Complex cos(Complex a, AngleUnit unit) const;
    Complex tan(Complex a, AngleUnit unit) const;

    BigReal sin(const BigReal &a, AngleUnit unit) const;
    BigReal cos(const BigReal &a, AngleUnit unit) const;
    BigReal tan(const BigReal &a, AngleUnit unit) const;

    BigReal sin(const BigInt &a, AngleUnit unit) const;
    BigReal cos(const BigInt &a, AngleUnit unit) const;
    BigReal tan(const BigInt &a, AngleUnit unit) const;

    BigComplex sin(const BigComplex &a, AngleUnit unit) const;
    BigComplex cos(const BigComplex &a, AngleUnit unit) const;
    BigComplex tan(const BigComplex &a, AngleUnit unit) const;

    // Hyperbolic ops
    double sinh(double a) const;
    double cosh(double a) const;
    double tanh(double a) const;

    Complex sinh(Complex a) const;
    Complex cosh(Complex a) const;
    Complex tanh(Complex a) const;

    BigReal sinh(const BigReal &a) const;
    BigReal cosh(const BigReal &a) const;
    BigReal tanh(const BigReal &a) const;
    BigComplex sinh(const BigComplex &a) const;
    BigComplex cosh(const BigComplex &a) const;
    BigComplex tanh(const BigComplex &a) const;

    // Inverse Trig ops
    double asin(double a, AngleUnit unit) const;
    double acos(double a, AngleUnit unit) const;
    double atan(double a, AngleUnit unit) const;

    Complex asin(Complex a, AngleUnit unit) const;
    Complex acos(Complex a, AngleUnit unit) const;
    Complex atan(Complex a, AngleUnit unit) const;

    BigReal asin(const BigReal &a, AngleUnit unit) const;
    BigReal acos(const BigReal &a, AngleUnit unit) const;
    BigReal atan(const BigReal &a, AngleUnit unit) const;
    BigComplex asin(const BigComplex &a, AngleUnit unit) const;
    BigComplex acos(const BigComplex &a, AngleUnit unit) const;
    BigComplex atan(const BigComplex &a, AngleUnit unit) const;

    // Inverse Trig Hyperbolic ops
    double asinh(double a) const;
    double acosh(double a) const;
    double atanh(double a) const;

    Complex asinh(Complex a) const;
    Complex acosh(Complex a) const;
    Complex atanh(Complex a) const;

    BigReal asinh(const BigReal &a) const;
    BigReal acosh(const BigReal &a) const;
    BigReal atanh(const BigReal &a) const;
    BigComplex asinh(const BigComplex &a) const;
    BigComplex acosh(const BigComplex &a) const;
    BigComplex atanh(const BigComplex &a) const;

    // Log ops
    double log(double a) const;
    double log(double a, double b) const;
    double ln(double a) const;

    Complex log(Complex a) const;
    Complex log(Complex a, Complex b) const;
    Complex ln(Complex a) const;

    // GCD / LCM (variadic fold over a list of integers)
    CollectionItem gcd(const Collection &a) const;
    CollectionItem lcm(const Collection &a) const;

    // Factorial
    double fact(double a) const;
    double gamma(double a) const;

    BigReal fact(const BigReal &a) const;
    BigReal gamma(const BigReal &a) const;

    std::int64_t fact(const Rational &a) const;
    std::int64_t gamma(const Rational &a) const;
    // Permute/Choose: the integer within the BigInt bound, the BigReal past it
    std::variant<BigInt, BigReal> permute(long long a, long long b) const;
    std::variant<BigInt, BigReal> choose(long long a, long long b) const;

    // Collection reductions
    CollectionItem mean(const Collection &a) const;
    CollectionItem min(const Collection &a) const;
    CollectionItem max(const Collection &a) const;
    CollectionItem median(const Collection &a) const;
    CollectionItem sum(const Collection &a) const;
    CollectionItem prod(const Collection &a) const;
    CollectionItem variance(const Collection &a) const;
    CollectionItem variance_pop(const Collection &a) const;
    CollectionItem stddev(const Collection &a) const;
    CollectionItem stddev_pop(const Collection &a) const;

  private:
    template <typename T> CollectionItem mean_scalar(std::span<const CollectionItem> items) const;
    template <typename T, bool IsMax>
    CollectionItem minmax_scalar(std::span<const CollectionItem> items) const;
    template <typename T> CollectionItem median_scalar(std::span<const CollectionItem> items) const;
    template <typename T> CollectionItem sum_scalar(std::span<const CollectionItem> items) const;
    template <typename T> CollectionItem prod_scalar(std::span<const CollectionItem> items) const;
    template <typename T, bool Sample>
    CollectionItem variance_scalar(std::span<const CollectionItem> items) const;
    template <typename T, bool Sample>
    CollectionItem stddev_scalar(std::span<const CollectionItem> items) const;
};
