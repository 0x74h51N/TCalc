/*
 * TCalc - High-performance native scientific calculator
 * Copyright (C) 2025 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "calc/pub/calculator.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "calc/internal/helpers.hpp"
#include "calc/pub/errors.hpp"
#include "collection/collection.hpp"

using tcalc::CollectionKind;
using tcalc::compute_target_arm;
using tcalc::promote_item;
using tcalc::ScalarArm;

namespace {

constexpr int kPairMeanDivisor = 2;
/// The median's index splits the sorted values into two halves.
constexpr std::ptrdiff_t kMedianHalves = 2;
/// A sample's variance needs two values to have one degree of freedom.
constexpr std::size_t kMinSampleSize = 2;

// Neumaier (Kahan-Babuska-Neumaier) compensated sum: error ~2*eps, independent of
// element count and magnitude spread (recovers low bits lost to cancellation).
// double scalar; complex componentwise.
template <typename T> T neumaier_sum(std::span<const CollectionItem> items) {
    if constexpr (std::is_same_v<T, Complex>) {
        const Complex first = std::get<Complex>(items[0]);
        double sr = first.real();
        double si = first.imag();
        double cr = 0.0;
        double ci = 0.0;
        for (std::size_t i = 1; i < items.size(); ++i) {
            const Complex v = std::get<Complex>(items[i]);
            const double vr = v.real();
            const double tr = sr + vr;
            cr += (std::abs(sr) >= std::abs(vr)) ? (sr - tr) + vr : (vr - tr) + sr;
            sr = tr;
            const double vi = v.imag();
            const double ti = si + vi;
            ci += (std::abs(si) >= std::abs(vi)) ? (si - ti) + vi : (vi - ti) + si;
            si = ti;
        }
        return Complex(sr + cr, si + ci);
    } else {
        double sum = std::get<double>(items[0]);
        double c = 0.0;
        for (std::size_t i = 1; i < items.size(); ++i) {
            const double v = std::get<double>(items[i]);
            const double t = sum + v;
            c += (std::abs(sum) >= std::abs(v)) ? (sum - t) + v : (v - t) + sum;
            sum = t;
        }
        return sum + c;
    }
}

// Compensated (Neumaier) sum of f(item) in double, for derived quantities.
template <typename F> double neumaier_sum_map(std::span<const CollectionItem> items, const F &f) {
    double sum = f(items[0]);
    double c = 0.0;
    for (std::size_t i = 1; i < items.size(); ++i) {
        const double v = f(items[i]);
        const double t = sum + v;
        c += (std::abs(sum) >= std::abs(v)) ? (sum - t) + v : (v - t) + sum;
        sum = t;
    }
    return sum + c;
}

// The column lifted item by item, for the rare result a double cannot give: the wide arm
// then reads every item as a scalar op would, not a double total already rounded.
std::vector<CollectionItem> lifted(std::span<const CollectionItem> items, ScalarArm target) {
    std::vector<CollectionItem> wide(items.begin(), items.end());
    for (auto &it : wide)
        promote_item(it, target);
    return wide;
}

// A result part a double cannot give: inf, the nan of a compensated inf, subnormal, or a 0
// whose total is not 0.
bool escaped(double result, double total) {
    return !std::isnormal(result) && total != 0;
}
bool escaped(const Complex &result, const Complex &total) {
    return escaped(result.real(), total.real()) || escaped(result.imag(), total.imag());
}

// `reduce` run again on the column in T's wide arm. A zero there is an overflow whose terms
// cancel (sum(1e308,1e308,-1e308,-1e308)), and it stays a T.
template <typename T, typename Reduce>
CollectionItem rerun_wide(std::span<const CollectionItem> items, const Reduce &reduce) {
    using Wide = std::conditional_t<std::is_same_v<T, Complex>, BigComplex, BigReal>;
    const auto wide =
        lifted(items, std::is_same_v<T, Complex> ? ScalarArm::BigComplex : ScalarArm::BigReal);
    const CollectionItem w =
        reduce.template operator()<Wide>(std::span<const CollectionItem>(wide));
    if (std::get<Wide>(w) == 0)
        return T{};
    return w;
}

template <typename T> CollectionItem mean_pair(const T &a, const T &b) {
    if constexpr (std::is_same_v<T, std::int64_t>) {
        const __int128 sum = static_cast<__int128>(a) + static_cast<__int128>(b);
        return static_cast<double>(sum) / kPairMeanDivisor;
    } else if constexpr (std::is_same_v<T, BigReal>) {
        return calc_detail::checked_div(a + b, BigReal(kPairMeanDivisor));
    } else {
        const T sum = a + b;
        const T m = sum / T(kPairMeanDivisor);
        if (!escaped(m, sum))
            return m;
        return mean_pair(tcalc::to_big(a), tcalc::to_big(b));
    }
}

// Per-column reduction over a List of Points: re-normalize each column's arm,
// then apply the scalar reducer. Shared by mean/min/max/median.
template <typename Reducer>
CollectionItem reduce_points(std::span<const CollectionItem> pts, const Reducer &reducer) {
    const auto &p0 = *std::get<std::shared_ptr<const Collection>>(pts[0]);
    const std::size_t k = p0.items().size();

    std::vector<CollectionItem> out;
    out.reserve(k);
    for (std::size_t j = 0; j < k; ++j) {
        std::vector<CollectionItem> column;
        column.reserve(pts.size());
        for (const auto &p : pts)
            column.push_back(std::get<std::shared_ptr<const Collection>>(p)->items()[j]);

        const ScalarArm arm = compute_target_arm(column);
        for (auto &c : column)
            promote_item(c, arm);
        out.push_back(reducer(std::span<const CollectionItem>(column)));
    }
    return std::make_shared<const Collection>(CollectionKind::Point, std::move(out));
}

// Shared reduction driver: guards + structural dispatch, identical for every op.
// `arm` is a per-arm reducer (callable as arm.operator()<T>(span)); the only thing
// each op varies is its name (for errors) and which scalar reducer it passes.
template <typename ArmReducer>
CollectionItem reduce_collection(
    const Collection &a, const char *name, ArmReducer arm, bool singleton_shortcut = true) {
    const auto &items = a.items();
    if (items.empty())
        throw CalculatorError((std::string(name) + " of an empty collection").c_str());
    if (a.kind == CollectionKind::Point)
        throw CalculatorError((std::string(name) + " is not defined for a single point").c_str());
    if (singleton_shortcut && items.size() == 1)
        return items[0];

    const auto on_column = [&](std::span<const CollectionItem> col) {
        return std::visit(
            [&](const auto &first) -> CollectionItem {
                using T = std::decay_t<decltype(first)>;
                return arm.template operator()<T>(col);
            },
            col[0]);
    };

    if (std::holds_alternative<std::shared_ptr<const Collection>>(items[0]))
        return reduce_points(items, on_column);
    return on_column(items);
}

} // namespace

template <typename T>
CollectionItem Calculator::mean_scalar(std::span<const CollectionItem> items) const {
    const std::size_t n = items.size();

    if constexpr (std::is_same_v<T, std::shared_ptr<const Collection>>) {
        (void)n;
        throw CalculatorError("mean: unexpected nested collection arm");
    } else if constexpr (std::is_same_v<T, std::int64_t>) {
        __int128 sum = 0;
        for (const auto &it : items)
            sum += std::get<std::int64_t>(it);
        return static_cast<double>(sum) / static_cast<double>(n);
    } else if constexpr (std::is_same_v<T, double> || std::is_same_v<T, Complex>) {
        const T sum = neumaier_sum<T>(items);
        const T m = sum / T(static_cast<double>(n));
        if (!escaped(m, sum))
            return m;
        return rerun_wide<T>(items, [this]<typename W>(std::span<const CollectionItem> col) {
            return mean_scalar<W>(col);
        });
    } else if constexpr (std::is_same_v<T, BigReal>) {
        BigReal acc = std::get<BigReal>(items[0]);
        for (std::size_t i = 1; i < n; ++i)
            acc += std::get<BigReal>(items[i]);
        return calc_detail::checked_div(acc, BigReal(static_cast<long long>(n)));
    } else {
        T acc = std::get<T>(items[0]);
        for (std::size_t i = 1; i < n; ++i)
            acc += std::get<T>(items[i]);
        return acc / T(static_cast<long long>(n));
    }
}

template <typename T, bool IsMax>
CollectionItem Calculator::minmax_scalar(std::span<const CollectionItem> items) const {
    if constexpr (std::is_same_v<T, std::shared_ptr<const Collection>>) {
        throw CalculatorError("minmax: unexpected nested collection arm");
    } else if constexpr (std::is_same_v<T, Complex> || std::is_same_v<T, BigComplex>) {
        throw CalculatorError("min-max not defined for complex values");
    } else {
        T best = std::get<T>(items[0]);
        for (std::size_t i = 1; i < items.size(); ++i) {
            const T &v = std::get<T>(items[i]);
            if constexpr (IsMax) {
                if (best < v)
                    best = v;
            } else {
                if (v < best)
                    best = v;
            }
        }
        return best;
    }
}

template <typename T>
CollectionItem Calculator::median_scalar(std::span<const CollectionItem> items) const {
    if constexpr (std::is_same_v<T, std::shared_ptr<const Collection>>) {
        throw CalculatorError("median: unexpected nested collection arm");
    } else if constexpr (std::is_same_v<T, Complex> || std::is_same_v<T, BigComplex>) {
        throw CalculatorError("median is not defined for complex values");
    } else {
        std::vector<T> v;
        v.reserve(items.size());
        for (const auto &it : items)
            v.push_back(std::get<T>(it));
        const auto mid = v.begin() + std::ssize(v) / kMedianHalves;
        std::nth_element(v.begin(), mid, v.end());
        if (v.size() % kParityModulus != 0)
            return CollectionItem{*mid};
        std::nth_element(v.begin(), mid - 1, mid);
        return mean_pair<T>(*(mid - 1), *mid);
    }
}

template <typename T>
CollectionItem Calculator::sum_scalar(std::span<const CollectionItem> items) const {
    if constexpr (std::is_same_v<T, std::shared_ptr<const Collection>>) {
        throw CalculatorError("sum: unexpected nested collection arm");
    } else if constexpr (std::is_same_v<T, std::int64_t>) {
        __int128 acc = 0;
        for (const auto &it : items)
            acc += std::get<std::int64_t>(it);
        if (acc > (std::numeric_limits<std::int64_t>::max)() ||
            acc < (std::numeric_limits<std::int64_t>::min)())
            return BigReal(acc);
        return static_cast<std::int64_t>(acc);
    } else if constexpr (std::is_same_v<T, double> || std::is_same_v<T, Complex>) {
        const T sum = neumaier_sum<T>(items);
        if (!escaped(sum, sum))
            return sum;
        return rerun_wide<T>(items, [this]<typename W>(std::span<const CollectionItem> col) {
            return sum_scalar<W>(col);
        });
    } else {
        T acc = std::get<T>(items[0]);
        for (std::size_t i = 1; i < items.size(); ++i)
            acc += std::get<T>(items[i]);
        return acc;
    }
}

template <typename T, bool Sample>
CollectionItem Calculator::variance_scalar(std::span<const CollectionItem> items) const {
    if constexpr (std::is_same_v<T, std::shared_ptr<const Collection>>) {
        throw CalculatorError("variance: unexpected nested collection arm");
    } else if constexpr (std::is_same_v<T, Complex> || std::is_same_v<T, BigComplex>) {
        throw CalculatorError("variance is not defined for complex values");
    } else if constexpr (std::is_same_v<T, BigReal>) {
        const std::size_t n = items.size();
        if (Sample && n < kMinSampleSize)
            throw CalculatorError("sample variance needs at least 2 elements");
        BigReal sum = 0;
        for (const auto &it : items)
            sum += std::get<BigReal>(it);
        const BigReal m = calc_detail::checked_div(sum, BigReal(static_cast<long long>(n)));
        BigReal ss = 0;
        for (const auto &it : items) {
            const BigReal d = std::get<BigReal>(it) - m;
            ss += d * d;
        }
        return calc_detail::checked_div(ss, BigReal(static_cast<long long>(Sample ? n - 1 : n)));
    } else {
        const std::size_t n = items.size();
        if (Sample && n < kMinSampleSize)
            throw CalculatorError("sample variance needs at least 2 elements");
        const auto wide = [&] {
            return variance_scalar<BigReal, Sample>(lifted(items, ScalarArm::BigReal));
        };
        if constexpr (std::is_same_v<T, std::int64_t>) {
            // Past 2^53 the items' spread is lost to the double they pass through.
            const auto past_double = [](const CollectionItem &it) {
                return !double_holds(std::get<std::int64_t>(it));
            };
            if (std::ranges::any_of(items, past_double))
                return wide();
        }
        // Read in the pass that squares the deviations: a constant column's variance is 0
        // whatever its mean rounds to.
        const double total = neumaier_sum_map(
            items, [](const CollectionItem &it) { return static_cast<double>(std::get<T>(it)); });
        const double m = total / static_cast<double>(n);
        const double first = static_cast<double>(std::get<T>(items[0]));
        bool spread = false;
        const double ss = neumaier_sum_map(items, [&](const CollectionItem &it) {
            const double x = static_cast<double>(std::get<T>(it));
            spread |= x != first;
            const double d = x - m;
            return d * d;
        });
        const double v = ss / static_cast<double>(Sample ? n - 1 : n);
        if (!spread)
            return 0.0;
        // Checked here: std's square root would carry a subnormal back into the normal range.
        if (!std::isnormal(v))
            return wide();
        return v;
    }
}

template <typename T, bool Sample>
CollectionItem Calculator::stddev_scalar(std::span<const CollectionItem> items) const {
    // The arm is the variance's, not T's: a widened variance answers in BigReal.
    const CollectionItem v = variance_scalar<T, Sample>(items);
    if (const auto *b = std::get_if<BigReal>(&v))
        return CollectionItem{this->sqrt(*b)};
    return CollectionItem{std::sqrt(std::get<double>(v))};
}

CollectionItem Calculator::mean(const Collection &a) const {
    return reduce_collection(a, "mean", [this]<typename T>(std::span<const CollectionItem> col) {
        return mean_scalar<T>(col);
    });
}

CollectionItem Calculator::min(const Collection &a) const {
    return reduce_collection(a, "min", [this]<typename T>(std::span<const CollectionItem> col) {
        return minmax_scalar<T, false>(col);
    });
}

CollectionItem Calculator::max(const Collection &a) const {
    return reduce_collection(a, "max", [this]<typename T>(std::span<const CollectionItem> col) {
        return minmax_scalar<T, true>(col);
    });
}

CollectionItem Calculator::median(const Collection &a) const {
    return reduce_collection(a, "median", [this]<typename T>(std::span<const CollectionItem> col) {
        return median_scalar<T>(col);
    });
}

CollectionItem Calculator::sum(const Collection &a) const {
    return reduce_collection(a, "sum", [this]<typename T>(std::span<const CollectionItem> col) {
        return sum_scalar<T>(col);
    });
}

CollectionItem Calculator::variance(const Collection &a) const {
    return reduce_collection(
        a,
        "variance",
        [this]<typename T>(std::span<const CollectionItem> col) {
            return variance_scalar<T, true>(col);
        },
        false);
}

CollectionItem Calculator::variance_pop(const Collection &a) const {
    return reduce_collection(
        a,
        "variance",
        [this]<typename T>(std::span<const CollectionItem> col) {
            return variance_scalar<T, false>(col);
        },
        false);
}

CollectionItem Calculator::stddev(const Collection &a) const {
    return reduce_collection(
        a,
        "stddev",
        [this]<typename T>(std::span<const CollectionItem> col) {
            return stddev_scalar<T, true>(col);
        },
        false);
}

CollectionItem Calculator::stddev_pop(const Collection &a) const {
    return reduce_collection(
        a,
        "stddev",
        [this]<typename T>(std::span<const CollectionItem> col) {
            return stddev_scalar<T, false>(col);
        },
        false);
}
