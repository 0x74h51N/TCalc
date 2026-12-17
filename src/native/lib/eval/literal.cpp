/*
 * TCalc - High-performance native scientific calculator
 * Copyright (C) 2026 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "eval/pub/literal.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "calc/internal/helpers.hpp"
#include "calc/pub/error_messages.hpp"
#include "calc/pub/errors.hpp"

namespace tcalc::eval {

namespace {

/// A typed exponent is held within this, past BigReal's range whatever the digits beside it, and
/// far enough from int64's edge that adding a digit count cannot overflow (#333).
constexpr long long kExponentClamp = 2 * std::numeric_limits<BigReal>::max_exponent10;

/// Largest power of ten that fits a signed 64-bit integer (10^18 < INT64_MAX < 10^19).
constexpr long long kMaxInt64PowerOfTen = 18;

constexpr auto kInt64Max = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
constexpr __int128 kMaxInt64_128 = std::numeric_limits<std::int64_t>::max();

/// Largest power of ten a double holds exactly, so one multiply or divide by it rounds once.
constexpr long long kMaxDoublePowerOfTen = 22;

template <typename T, long long MaxPower> constexpr auto make_powers_of_ten() {
    std::array<T, static_cast<std::size_t>(MaxPower) + 1> table{};
    table.at(0) = 1;
    for (std::size_t i = 1; i < table.size(); ++i) {
        table.at(i) = table.at(i - 1) * static_cast<T>(kDecimalBase);
    }
    return table;
}

constexpr auto kInt64PowersOfTen = make_powers_of_ten<std::int64_t, kMaxInt64PowerOfTen>();
constexpr auto kDoublePowersOfTen = make_powers_of_ten<double, kMaxDoublePowerOfTen>();

/// Below 10^digits10 a literal has at most digits10 digits, so real_double_or_big would not
/// promote it.
constexpr std::int64_t kShortDoubleCoeffLimit =
    kInt64PowersOfTen.at(std::numeric_limits<double>::digits10);

std::int64_t power_of_ten(long long exp) {
    return kInt64PowersOfTen.at(static_cast<std::size_t>(exp));
}

struct UintRead {
    std::string_view rest;
    bool fits_int64 = false;
};

/// Parse leading unsigned digits into out; 0 digits yields rest == text and fits_int64 == true.
UintRead read_uint(std::string_view text, std::uint64_t &out) {
    out = 0;
    const char *const end = std::to_address(text.end());
    const auto [ptr, ec] = std::from_chars(std::to_address(text.begin()), end, out);
    return {std::string_view(ptr, end), ec != std::errc::result_out_of_range && out <= kInt64Max};
}

bool read_clamped_exponent(std::string_view text, long long &out) {
    if (text.starts_with(kPlusSign)) {
        text.remove_prefix(1);
    }
    long long raw = 0;
    const char *const end = std::to_address(text.end());
    const auto [ptr, ec] = std::from_chars(std::to_address(text.begin()), end, raw);
    if (ptr != end || ec == std::errc::invalid_argument) {
        return false;
    }
    if (ec == std::errc::result_out_of_range) {
        out = text.starts_with(kMinusSign) ? -kExponentClamp : kExponentClamp;
        return true;
    }
    out = std::clamp(raw, -kExponentClamp, kExponentClamp);
    return true;
}

/// A literal as coeff * 10^power.
struct Decimal {
    std::int64_t coeff = 0;
    long long power = 0;
};

/// Reads the fraction and exponent after a dot when the unscaled value fits int64.
std::optional<Decimal> read_dotted_decimal(std::int64_t whole, std::string_view after_dot) {
    std::uint64_t fraction = 0;
    const auto [after_frac, frac_fits] = read_uint(after_dot, fraction);
    if (!frac_fits) {
        return std::nullopt;
    }
    const auto frac_len = static_cast<long long>(after_dot.size() - after_frac.size());

    long long exp = 0;
    if (!after_frac.empty() && !read_clamped_exponent(after_frac.substr(1), exp)) {
        return std::nullopt;
    }

    __int128 coeff = fraction;
    if (whole != 0) {
        if (frac_len > kMaxInt64PowerOfTen) {
            return std::nullopt;
        }
        coeff += static_cast<__int128>(whole) * power_of_ten(frac_len);
    }
    if (coeff > kMaxInt64_128) {
        return std::nullopt;
    }
    return Decimal{.coeff = static_cast<std::int64_t>(coeff), .power = exp - frac_len};
}

/// Exact Rational when the power of ten and the scaled numerator fit int64.
std::optional<Rational> exact_rational(Decimal decimal) {
    if (decimal.power < -kMaxInt64PowerOfTen || decimal.power > kMaxInt64PowerOfTen) {
        return std::nullopt;
    }
    if (decimal.power < 0) {
        return Rational(decimal.coeff, power_of_ten(-decimal.power));
    }
    const __int128 num = static_cast<__int128>(decimal.coeff) * power_of_ten(decimal.power);
    if (num > kMaxInt64_128) {
        return std::nullopt;
    }
    return Rational(static_cast<std::int64_t>(num));
}

/// Clinger's fast path: both operands are exact doubles, so the result has strtod's bits.
std::optional<double> short_double(Decimal decimal) {
    if (decimal.coeff >= kShortDoubleCoeffLimit || decimal.power < -kMaxDoublePowerOfTen ||
        decimal.power > kMaxDoublePowerOfTen) {
        return std::nullopt;
    }
    const double coeff = to_double(decimal.coeff);
    if (decimal.power < 0) {
        return coeff / kDoublePowersOfTen.at(static_cast<std::size_t>(-decimal.power));
    }
    return coeff * kDoublePowersOfTen.at(static_cast<std::size_t>(decimal.power));
}

/// Leading base-10 power of a literal whose double conversion overflowed or underflowed.
long long leading_power(std::string_view number) {
    const auto e_pos = number.find_first_of(kExponentMarks);
    const std::string_view mantissa = number.substr(0, e_pos);
    long long exp = 0;
    if (e_pos != std::string_view::npos) {
        read_clamped_exponent(number.substr(e_pos + 1), exp);
    }
    const auto dot = std::min(mantissa.find(kDecimalPoint), mantissa.size());
    const auto first_nz = mantissa.find_first_not_of(kZeroOrPoint);
    if (first_nz < dot) {
        return exp + static_cast<long long>(dot - first_nz) - 1;
    }
    return exp - static_cast<long long>(first_nz - dot);
}

/// A non-zero decimal's mantissa without its dot and the zeros around its digits.
auto mantissa_digits(std::string_view number) {
    const std::string_view mantissa = number.substr(0, number.find_first_of(kExponentMarks));
    const auto first = mantissa.find_first_not_of(kZeroOrPoint);
    const auto last = mantissa.find_last_not_of(kZeroOrPoint);
    return mantissa.substr(first, last - first + 1) |
           std::views::filter([](char c) { return c != kDecimalPoint; });
}

/// Whether two non-zero decimal texts are the same number, read in place.
bool same_decimal(std::string_view a, std::string_view b) {
    return leading_power(a) == leading_power(b) &&
           std::ranges::equal(mantissa_digits(a), mantissa_digits(b));
}

Value real_double_or_big(std::string_view number) {
    // strtod, not from_chars: libc++ has from_chars for double only from LLVM 20 (macOS).
    const std::string text(number);
    char *stop = nullptr;
    errno = 0;
    const double d = std::strtod(text.c_str(), &stop);
    if (stop != std::to_address(text.end())) {
        // Non-numeric fallback tokens ("€", "si") throw Boost's runtime error, which the app
        // shows as Invalid inputs.
        return Value{BigReal(text)};
    }
    // ERANGE also marks a subnormal, which stays a double below.
    if (errno == ERANGE && (d == 0.0 || std::isinf(d))) {
        const long long leading = leading_power(number);
        if (leading > std::numeric_limits<BigReal>::max_exponent10) {
            throw CalculatorError(std::string(errmsg::kUndefined), ErrorKind::Invalid);
        }
        if (leading < std::numeric_limits<BigReal>::min_exponent10) {
            return Value{0.0};
        }
        return Value{BigReal(text)};
    }
    // digits10 holds only for normal doubles; a subnormal can lose digits below that (#264, #345).
    if (std::fpclassify(d) == FP_SUBNORMAL ||
        tcalc::detail::significant_digits(number) > std::numeric_limits<double>::digits10) {
        if (!same_decimal(number, tcalc::detail::shortest_decimal(d))) {
            return Value{BigReal(text)};
        }
    }
    return Value{d};
}

Value lift_imaginary(const Value &real) {
    if (const auto *i = std::get_if<std::int64_t>(&real)) {
        return past_exact_int(real) ? Value{calc_detail::big_complex(BigReal(0), to_big(*i))}
                                    : Value{Complex(0.0, to_double(*i))};
    }
    if (const auto *d = std::get_if<double>(&real)) {
        return Value{Complex(0.0, *d)};
    }
    return Value{calc_detail::big_complex(BigReal(0), std::get<BigReal>(real))};
}

} // namespace

Value literal_value(std::string_view text) {
    const bool imaginary = !text.empty() && text.back() == kImaginarySuffix;
    if (imaginary) {
        text.remove_suffix(1);
    }
    std::uint64_t whole = 0;
    const auto [rest, whole_fits] = read_uint(text, whole);
    if (rest.empty()) {
        const Value real = whole_fits ? Value{static_cast<std::int64_t>(whole)}
                                      : Value{BigReal(std::string(text))};
        return imaginary ? lift_imaginary(real) : real;
    }

    std::optional<Decimal> decimal;
    if (whole_fits && rest.starts_with(kDecimalPoint)) {
        decimal = read_dotted_decimal(static_cast<std::int64_t>(whole), rest.substr(1));
        if (decimal && !imaginary) {
            if (const auto exact = exact_rational(*decimal)) {
                return Value{*exact};
            }
        }
    } else if (long long exp = 0; whole_fits && read_clamped_exponent(rest.substr(1), exp)) {
        decimal = Decimal{.coeff = static_cast<std::int64_t>(whole), .power = exp};
    }
    if (decimal) {
        if (const auto d = short_double(*decimal)) {
            return imaginary ? Value{Complex(0.0, *d)} : Value{*d};
        }
    }

    const Value real = real_double_or_big(text);
    return imaginary ? lift_imaginary(real) : real;
}

} // namespace tcalc::eval
