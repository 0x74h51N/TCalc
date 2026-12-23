/*
 * TCalc - Copyright (C) 2025 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>

#include "calc/pub/errors.hpp"
#include "collection/collection.hpp"
#include "types.hpp"

namespace tcalc {

/// Runtime value: every type an expression can evaluate to.
using Value =
    std::variant<std::int64_t, double, Complex, BigReal, BigComplex, Rational, Collection, BigInt>;

/// Variant arms, in variant index order.
enum class Arm : std::uint8_t { Int64, Double, Cx, Big, BigCx, Rat, Coll, BigInt, Count };

/// Arm must name the variant's own index, since arm_of() reads one as the other.
template <Arm A, class T>
inline constexpr bool kArmIs =
    std::is_same_v<std::variant_alternative_t<static_cast<std::size_t>(A), Value>, T>;

static_assert(kArmIs<Arm::Int64, std::int64_t>);
static_assert(kArmIs<Arm::Double, double>);
static_assert(kArmIs<Arm::Cx, Complex>);
static_assert(kArmIs<Arm::Big, BigReal>);
static_assert(kArmIs<Arm::BigCx, BigComplex>);
static_assert(kArmIs<Arm::Rat, Rational>);
static_assert(kArmIs<Arm::Coll, Collection>);
static_assert(kArmIs<Arm::BigInt, BigInt>);
static_assert(std::variant_size_v<Value> == static_cast<std::size_t>(Arm::Count));

/// The arm that holds T, read at compile time.
template <class T>
inline constexpr Arm kArmOf = []<std::size_t... I>(std::index_sequence<I...>) {
    Arm arm = Arm::Count;
    ((arm = kArmIs<static_cast<Arm>(I), T> ? static_cast<Arm>(I) : arm), ...);
    return arm;
}(std::make_index_sequence<std::variant_size_v<Value>>{});

using ArmMask = std::uint8_t;

constexpr ArmMask arm_bit(Arm a) {
    return static_cast<ArmMask>(1U << static_cast<unsigned>(a));
}
constexpr Arm arm_of(const Value &v) {
    return static_cast<Arm>(v.index());
}
constexpr bool has_arm(ArmMask m, Arm a) {
    return (m & arm_bit(a)) != 0;
}

/// The real-numeric arms. The lattice only widens these; a complex or a collection
/// argument is routed elsewhere or rejected.
inline bool is_num_or_big(const Value &v) {
    switch (arm_of(v)) {
    case Arm::Int64:
    case Arm::Double:
    case Arm::Big:
    case Arm::Rat:
    case Arm::BigInt:
        return true;
    default:
        return false;
    }
}

/// An exact fraction, if the value is one. A double is never lifted: 0.1 has no exact
/// rational form, and pretending otherwise would fake precision.
inline std::optional<Rational> to_rational(const Value &v) {
    if (const auto *r = std::get_if<Rational>(&v))
        return *r;
    if (const auto *i = std::get_if<std::int64_t>(&v))
        return Rational(*i);
    return std::nullopt;
}

/// Leave the exact domain: an integral fraction becomes an integer, any other becomes
/// a double. Non-rationals pass through.
inline Value rational_downcast(const Value &v) {
    if (const auto *r = std::get_if<Rational>(&v)) {
        if (r->denominator() == 1)
            return Value{r->numerator()};
        return Value{r->to_double()};
    }
    return v;
}

/// Narrow to double. One overload per arm that has a real value; the complex arms and
/// Collection have none, so narrowing one is a compile error rather than a silent 0.0.
inline double to_double(double d) {
    return d;
}
inline double to_double(std::int64_t i) {
    return static_cast<double>(i);
}
inline double to_double(const Rational &r) {
    return r.to_double();
}
inline double to_double(const BigReal &b) {
    return b.convert_to<double>();
}

namespace detail {
// Longest shortest round-trip text of a double (sign, 17 digits, point, exponent).
inline constexpr std::size_t kShortestDoubleChars = 32;

// The shortest decimal that reads back as `d`: the value the user wrote or was shown.
// Its binary value carries the rounding past 16 digits (1e308 is 1.00000000000000001097e308).
inline std::string shortest_decimal(double d) {
    std::array<char, kShortestDoubleChars> buf{};
    const auto end = std::to_chars(buf.data(), std::to_address(buf.end()), d).ptr;
    return {buf.data(), end};
}
} // namespace detail

/// The digits BigReal's arithmetic is right to: Boost's division and product are off by up to
/// 1e-64 relative, past the 50 it promises (docs/superpowers/findings/combinatorics.md,
/// 2026-11-28). A digit past these is noise; one before them, like the .5 of 10^{60}+1/2, is not.
inline constexpr int kBigRealRightDigits = 62;

/// Round v to kBigRealRightDigits decimal digits using radix-10 scalbn (exact shift).
/// Zero and non-finite values pass through unchanged.
inline BigReal round_bigreal(const BigReal &v) {
    using boost::multiprecision::isfinite;
    using boost::multiprecision::round;
    using boost::multiprecision::scalbn;
    if (v == 0 || !isfinite(v)) {
        return v;
    }
    // scalbn multiplies by the radix, 10 here, to a power: exact, where a division would not be.
    const auto shift = kBigRealRightDigits - 1 - v.backend().order();
    return scalbn(round(scalbn(v, shift)), -shift);
}

/// v snapped to the integer it equals at the digits BigReal's arithmetic is right to: a value
/// that is exactly N can sit just under N in the noise, and the integer extractions read it.
/// Never snaps to zero: that would turn ceil of a tiny positive value into 0.
inline BigReal snap_integer(const BigReal &v) {
    using boost::multiprecision::abs;
    using boost::multiprecision::isfinite;
    using boost::multiprecision::round;
    using boost::multiprecision::scalbn;
    if (!isfinite(v)) {
        return v;
    }
    static const BigReal resolution = scalbn(BigReal(1), -kBigRealRightDigits);
    BigReal n = round(v);
    if (n == v || n == 0) {
        return v;
    }
    if (abs(n - v) < abs(n) * resolution) {
        return n;
    }
    return v;
}

/// a / b, the short quotient when Boost's own product gives a back, or the snapped integer when
/// a cut repeating operand left guard noise without satisfying q * b == a (#288, #303).
inline BigReal checked_div(const BigReal &a, const BigReal &b) {
    BigReal q = a / b;
    if (q == 0 || !boost::multiprecision::isfinite(q)) {
        return q;
    }
    BigReal c = round_bigreal(q);
    if (c != q && c * b == a) {
        return c;
    }
    BigReal s = snap_integer(q);
    if (s != q && (q * b != a || b != round_bigreal(b))) {
        return s;
    }
    return q;
}

/// Widen to BigReal. int64 converts exactly through boost's integral ctor; routing it
/// through double would corrupt anything past 2^53. A Rational is divided in BigReal for
/// the same reason: through double a degree of 1/3 kept 16 digits. The complex arms have no
/// BigReal form.
inline BigReal to_big(const BigReal &b) {
    return b;
}
inline BigReal to_big(const Rational &r) {
    if (r.denominator() == 1) {
        return BigReal(r.numerator());
    }
    return checked_div(BigReal(r.numerator()), BigReal(r.denominator()));
}
inline BigReal to_big(std::int64_t i) {
    return BigReal(i);
}
inline BigReal to_big(double d) {
    return BigReal(detail::shortest_decimal(d));
}
/// Rounded from its leading digits, which are all BigReal reads of its text: the whole text of
/// a 16384-bit integer takes 0.8 ms, its leading digits 0.02 ms.
inline BigReal to_big(const BigInt &n) {
    // msb reads no bit in zero (the divisor of 2^{64}/0).
    if (n == 0)
        return BigReal(0);
    // More digits than BigReal reads, guard digits included.
    constexpr std::int64_t kLeadingDigits = 100;
    const double bits =
        static_cast<double>(boost::multiprecision::msb(boost::multiprecision::abs(n)));
    const auto digits =
        static_cast<std::int64_t>(bits * std::numbers::ln2 * std::numbers::log10e) + 1;
    const auto ten = std::max<std::int64_t>(digits - kLeadingDigits, 0);
    // The division truncates toward zero, so the leading digits keep n's sign.
    const BigInt lead =
        n / boost::multiprecision::pow(BigInt(kDecimalBase), static_cast<unsigned>(ten));
    return BigReal(lead.str() + kExponentMarks.front() + std::to_string(ten));
}

/// n as an int64, when it fits.
inline std::optional<std::int64_t> int64_of(const BigInt &n) {
    if (n < std::numeric_limits<std::int64_t>::min() ||
        n > std::numeric_limits<std::int64_t>::max()) {
        return std::nullopt;
    }
    return n.convert_to<std::int64_t>();
}

/// An integer past the BigInt bound, which takes BigReal's path. Read from the top bit: comparing
/// with the bound and its negation built 16385 bits on every call (39 ns). msb of zero throws.
inline bool past_int_bound(const BigInt &n) {
    return n != 0 && boost::multiprecision::msb(boost::multiprecision::abs(n)) > kMaxIntBits;
}
/// A BigReal whose integer would be past the bound, so none is built (nCr(100000,50000)).
inline bool past_int_bound(const BigReal &x) {
    static const BigReal kIntLimit =
        boost::multiprecision::ldexp(BigReal(1), static_cast<int>(kMaxIntBits + 1));
    return boost::multiprecision::abs(x) >= kIntLimit;
}

/// Widen to Complex. The real arms embed with a zero imaginary part. BigReal has no
/// overload on purpose: pairing it with a complex must join upward to BigComplex, never
/// narrow the BigReal into a double-precision complex.
inline Complex to_complex(const Complex &c) {
    return c;
}
inline Complex to_complex(std::int64_t i) {
    return Complex(static_cast<double>(i), 0.0);
}
inline Complex to_complex(double d) {
    return Complex(d, 0.0);
}
inline Complex to_complex(const Rational &r) {
    return Complex(r.to_double(), 0.0);
}

/// An integer past 2^53, which a Complex's double parts may not hold exactly.
inline bool past_exact_int(const Value &v) {
    const auto r = to_rational(v);
    return r && r->denominator() == 1 && !double_holds(r->numerator());
}

/// Every operand an integer: an int64, a BigInt or a whole Rational.
inline bool all_whole(std::span<const Value> args) {
    return std::ranges::all_of(args, [](const Value &v) {
        const auto r = to_rational(v);
        return std::holds_alternative<BigInt>(v) || (r && r->denominator() == 1);
    });
}

namespace detail {
using BigComplexComponent = boost::multiprecision::cpp_bin_float_50;

// BigReal's backend does not interconvert with BigComplex's component type, so the
// real part is wrapped through it explicitly.
inline BigComplex real_to_big_complex(const BigReal &b) {
    return BigComplex(BigComplexComponent(b), BigComplexComponent(0));
}
} // namespace detail

/// Widen to BigComplex, the top of the lattice: every numeric arm converts here.
inline BigComplex to_big_complex(const BigComplex &bc) {
    return bc;
}
inline BigComplex to_big_complex(const Complex &c) {
    return BigComplex(
        detail::BigComplexComponent(detail::shortest_decimal(c.real())),
        detail::BigComplexComponent(detail::shortest_decimal(c.imag())));
}
inline BigComplex to_big_complex(const BigReal &b) {
    return detail::real_to_big_complex(b);
}
inline BigComplex to_big_complex(std::int64_t i) {
    return detail::real_to_big_complex(to_big(i));
}
inline BigComplex to_big_complex(double d) {
    return detail::real_to_big_complex(to_big(d));
}
inline BigComplex to_big_complex(const Rational &r) {
    return detail::real_to_big_complex(to_big(r));
}
inline BigComplex to_big_complex(const BigInt &n) {
    return detail::real_to_big_complex(to_big(n));
}

namespace detail {
// From here up a value whose digits end in zeros is written in scientific form.
inline constexpr std::int64_t kScientificFrom = 10'000'000'000;

// A decimal text's mantissa cut after its last non-zero digit; empty for a zero.
inline std::string_view mantissa_to_last_nonzero(std::string_view text) {
    const std::string_view mantissa = text.substr(0, text.find_first_of(kExponentMarks));
    return mantissa.substr(0, mantissa.find_last_not_of(kZeroOrPoint) + 1);
}
// The digits of a decimal text before its exponent, trailing zeros dropped.
inline int significant_digits(std::string_view text) {
    return static_cast<int>(std::ranges::count_if(
        mantissa_to_last_nonzero(text), [](char c) { return c >= '0' && c <= '9'; }));
}
// Shared decimal formatter for BigReal (cpp_dec_float) and BigComplexComponent (cpp_bin_float).
// Normalizes signed zero (-0 on cpp_bin_float) to "0" and leaves non-finite text untouched.
template <class Float> inline std::string format_float(const Float &v, int digits) {
    using boost::multiprecision::abs;
    using boost::multiprecision::isfinite;
    if (v == 0) {
        return "0";
    }
    std::string text = v.str(digits);
    if (!isfinite(v)) {
        return text;
    }
    // The rounded text decides: 9999999999.999999999999 writes as 10000000000 at 20 digits.
    if (abs(Float(text)) < kScientificFrom) {
        return text;
    }
    return v.str(significant_digits(text));
}
} // namespace detail

/// Write an exact value as decimal text: `digits` significant digits, rounded from the
/// value itself, trailing zeros dropped. Boost writes the scientific form once the exponent
/// passes the digits, so a value past kScientificFrom is written with only its significant
/// digits and its trailing zeros become the exponent (10000000000 is 1e+10).
inline std::string decimal_text(const BigReal &b, int digits) {
    return detail::format_float(b, digits);
}
inline std::string decimal_text(std::int64_t i, int digits) {
    return decimal_text(to_big(i), digits);
}
inline std::string decimal_text(const Rational &r, int digits) {
    return decimal_text(to_big(r), digits);
}
inline std::string decimal_text(const BigInt &n, int digits) {
    return decimal_text(to_big(n), digits);
}
/// Every digit of n, its trailing zeros written as an exponent (1e20), as the literal reads back.
inline std::string integer_text(const BigInt &n) {
    const std::string text = n.str();
    const std::string_view digits = detail::mantissa_to_last_nonzero(text);
    const std::size_t zeros = text.size() - digits.size();
    if (zeros == 0) {
        return text;
    }
    return std::string(digits) + kExponentMarks.front() + std::to_string(zeros);
}
/// A part that is zero is not written; both zero is "0". An imaginary part written as 1 is
/// written i, as a Complex writes it; the rounded text decides, as for a BigReal.
/// Formats cpp_bin_float_50 components directly so exact binary values never pick up
/// cpp_bin_float -> cpp_dec_float guard-digit noise (#303).
inline std::string decimal_text(const BigComplex &c, int digits) {
    const auto &re = c.real();
    const auto &im = c.imag();
    if (im == 0) {
        return detail::format_float(re, digits);
    }
    std::string imag = detail::format_float(im, digits);
    if (imag == "1" || imag == "-1") {
        imag.pop_back();
    }
    imag += "i";
    if (re == 0) {
        return imag;
    }
    return detail::format_float(re, digits) + (imag.front() != '-' ? "+" : "") + imag;
}

/// Wrap a kernel's result into a Value. The reducers return CollectionItem, which is a
/// different variant, so it is unwrapped here.
inline Value to_value(std::int64_t v) {
    return Value{v};
}
/// intdiv returns `long long`, a distinct type from int64_t under LP64. Without this
/// overload the call is ambiguous against the double one.
inline Value to_value(long long v) {
    return Value{static_cast<std::int64_t>(v)};
}
inline Value to_value(double v) {
    return Value{v};
}
inline Value to_value(const Complex &v) {
    return Value{v};
}
inline Value to_value(const BigReal &v) {
    return Value{v};
}
inline Value to_value(const BigComplex &v) {
    return Value{v};
}
inline Value to_value(const Rational &v) {
    return Value{v};
}
/// The one narrowing out of a BigInt: int64 when it fits, BigReal past the bound.
inline Value to_value(const BigInt &v) {
    if (const auto i = int64_of(v)) {
        return Value{*i};
    }
    return past_int_bound(v) ? Value{to_big(v)} : Value{v};
}
template <class... T> Value to_value(const std::variant<T...> &v) {
    return std::visit([](const auto &x) { return to_value(x); }, v);
}
inline Value to_value(const Collection &v) {
    return Value{v};
}
inline Value to_value(const Value &v) {
    return v;
}

inline Value to_value(const CollectionItem &it) {
    return std::visit(
        [](const auto &x) -> Value {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, std::shared_ptr<const Collection>>)
                return Value{*x};
            else
                return to_value(x);
        },
        it);
}

} // namespace tcalc
