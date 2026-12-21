#pragma once

#include <bit>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <boost/multiprecision/cpp_complex.hpp>
#include <boost/multiprecision/cpp_dec_float.hpp>
#include <boost/multiprecision/cpp_int.hpp>
#include <boost/rational.hpp>

constexpr int kBigRealPrecisionDigits = 50;

/// The base of a decimal numeral, of a bare log and of ⏨.
inline constexpr int kDecimalBase = 10;
/// The point of a decimal numeral.
inline constexpr char kDecimalPoint = '.';
/// The letters that start a decimal numeral's exponent.
inline constexpr std::string_view kExponentMarks = "eE";
/// The characters around a decimal numeral's significant digits.
inline constexpr std::string_view kZeroOrPoint = "0.";
/// The signs an exponent may carry.
inline constexpr char kPlusSign = '+';
inline constexpr char kMinusSign = '-';
/// The suffix of an imaginary number token.
inline constexpr char kImaginarySuffix = 'i';
/// The power of a square, and the degree of its root.
inline constexpr int kSquare = 2;
/// The power of a cube, and the degree of its root.
inline constexpr int kCube = 3;
/// The modulus that splits the integers into even and odd.
inline constexpr int kParityModulus = 2;
/// 2^53: past it a double no longer holds every integer.
inline constexpr std::int64_t kExactIntLimit = std::int64_t{1}
                                               << std::numeric_limits<double>::digits;
/// An integer a double holds exactly, within 2^53 either way.
inline constexpr bool double_holds(std::int64_t n) {
    return n >= -kExactIntLimit && n <= kExactIntLimit;
}

// Wider exponent range so expressions like 1e-100000000 remain representable
// (cpp_dec_float_50 underflows at |exponent10| > 67108864).
using BigReal = boost::multiprecision::number<
    boost::multiprecision::cpp_dec_float<kBigRealPrecisionDigits, std::int64_t>>;

using Complex = std::complex<double>;

/// A whole number past int64, every digit kept.
using BigInt = boost::multiprecision::cpp_int;

/// The largest msb of a BigInt (about 4932 digits); past it an integer takes BigReal's path. The
/// bound was the cost of a gcd and lcm fold: an lcm of 40 arguments up to it takes 1 ms, most of
/// it Boost's division in each gcd step.
inline constexpr std::size_t kMaxIntBits = 16384;

using BigComplex = boost::multiprecision::cpp_complex_50;

/// Exact rational number backed by boost::rational<int64_t>.
struct Rational {
    boost::rational<std::int64_t> frac{0};

    constexpr Rational() = default;
    explicit Rational(std::int64_t n)
        : frac(n) {}
    Rational(std::int64_t num, std::int64_t den)
        : frac(num, den) {}
    explicit Rational(boost::rational<std::int64_t> f)
        : frac(f) {}

    static Rational from_int(std::int64_t n) { return Rational(n); }

    [[nodiscard]] std::int64_t numerator() const { return frac.numerator(); }
    [[nodiscard]] std::int64_t denominator() const { return frac.denominator(); }

    [[nodiscard]] double to_double() const { return boost::rational_cast<double>(frac); }

    bool operator==(const Rational &o) const noexcept { return frac == o.frac; }

    bool operator!=(const Rational &o) const noexcept { return !(*this == o); }
};

/// A fraction the cast to double holds exactly: a power of two denominator over an exact integer.
inline bool double_holds(const Rational &x) {
    return std::has_single_bit(static_cast<std::uint64_t>(x.denominator())) &&
           double_holds(x.numerator());
}
