#include "calc/internal/helpers.hpp"
#include "calc/pub/calculator.hpp"
#include "internal/test_helpers.hpp"

#include <cmath>
#include <complex>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace {

/// Generic test-row template: id label, input value, expected value. Mirrors
/// test_eval.cpp's local Case so each shape below drives one table instead of
/// a wall of TEST_CASE blocks.
template <typename InputT, typename ExpectedT> struct Case {
    const char *id;
    InputT input;
    ExpectedT expected;
};

using U = Calculator::AngleUnit;
using F = Calculator::TrigFn;
using Z = Calculator::Complex;

/// A real trig call: which method, the argument, and the unit.
struct UnitArg {
    double (Calculator::*fn)(double, U) const;
    double a;
    U unit;
};
/// Same shape as UnitArg, plus the tolerance to compare within (0.0 means exactly).
struct UnitArgTol {
    double (Calculator::*fn)(double, U) const;
    double a;
    U unit;
    double tol;
};
/// Case row for a real trig call compared within its own row's tolerance.
using RealTolCase = Case<UnitArgTol, double>;
/// Case row for a real trig call that must throw (a tan pole).
using RealThrowCase = Case<UnitArg, std::monostate>;

/// A one-argument call with no shared signature (sinh takes no unit, unlike asin/atan), so
/// the row carries its own invocation and an optional tolerance (nullopt means exact).
struct OneLinerArg {
    std::function<double(const Calculator &)> call;
    std::optional<double> eps;
};
/// Case row for the hyperbolic/inverse one-liners.
using OneLinerCase = Case<OneLinerArg, double>;

/// A complex trig call and which component of the result to read.
struct ComplexArg {
    Z (Calculator::*fn)(Z, U) const;
    Z a;
    bool real_part;
};
/// Case row for complex trig, compared within a shared per-table tolerance.
using ComplexCase = Case<ComplexArg, double>;

/// A BigReal call with an angle unit: which overload, the argument as text, and the unit.
struct BigUnitArg {
    BigReal (Calculator::*fn)(const BigReal &, U) const;
    const char *x;
    U unit;
};
/// Case row for a BigReal call with a unit, compared against python-flint text.
using BigUnitCase = Case<BigUnitArg, const char *>;

/// A BigReal call with no unit: which overload and the argument as text.
struct BigArg {
    BigReal (Calculator::*fn)(const BigReal &) const;
    const char *x;
};
/// Case row for a BigReal call with no unit, compared against python-flint text.
using BigCase = Case<BigArg, const char *>;

/// A BigComplex call with an angle unit: which overload, the argument's parts as text, and
/// the unit.
struct BigCxUnitArg {
    BigComplex (Calculator::*fn)(const BigComplex &, U) const;
    const char *re;
    const char *im;
    U unit;
};
/// A BigComplex call with no unit: which overload and the argument's parts as text.
struct BigCxArg {
    BigComplex (Calculator::*fn)(const BigComplex &) const;
    const char *re;
    const char *im;
};
/// The expected result's parts as python-flint text.
struct BigCxParts {
    const char *re;
    const char *im;
};
/// Case row for a BigComplex call with a unit.
using BigCxUnitCase = Case<BigCxUnitArg, BigCxParts>;
/// Case row for a BigComplex call with no unit.
using BigCxCase = Case<BigCxArg, BigCxParts>;

/// half_turns's own argument shape: a turns value and the unit it is read in.
struct TurnArg {
    Rational t;
    U unit;
};
/// Case row for half_turns: an exact Rational result, or nullopt when the guard declines.
using HalfTurnCase = Case<TurnArg, std::optional<Rational>>;

/// exact_half_turns/real_half_turns's argument shape: which function, t in half turns, and
/// (for real_half_turns rows only) the row's own tolerance; unused rows leave it zero.
struct FnTurnArg {
    F fn;
    Rational t;
    double eps = 0.0;
};
/// Case row for exact_half_turns: a Rational result, or nullopt when the value is irrational.
using ExactTurnCase = Case<FnTurnArg, std::optional<Rational>>;
/// Case row for exact_half_turns at a tan pole, which raises instead of returning.
using ExactTurnThrowCase = Case<FnTurnArg, std::monostate>;
/// Case row for real_half_turns compared within its own row's tolerance.
using RealTurnCase = Case<FnTurnArg, double>;

} // namespace

void unit_trig(TestContext &ctx) {
    Calculator c;

    // A real trig call compared against a reference: well-known-angle sanity checks and
    // turn-boundary drift checks are the same measurement, so they share one table. Each row
    // states its own tolerance; 0.0 means the comparison is exact (approx(a, b, 0.0) is
    // abs(a - b) <= 0.0, i.e. bit-exact, not a small epsilon).
    constexpr double kDegTol = 1e-9;
    constexpr double kDriftTol = 1e-15;
    const std::vector<RealTolCase> trig_tol_cases = {
        {.id = "sin degrees", .input = {&Calculator::sin, 90.0, U::DEG, kDegTol}, .expected = 1.0},
        {.id = "cos degrees",
         .input = {&Calculator::cos, 180.0, U::DEG, kDegTol},
         .expected = -1.0},
        {.id = "tan degrees", .input = {&Calculator::tan, 45.0, U::DEG, kDegTol}, .expected = 1.0},
        // to_radians scales by an inexact pi/180, so the absolute error grows with the argument:
        // sin(1e15 + 45) in degrees was wrong by 8.9e-4. Reducing modulo a full turn first is
        // exact, since 360 is an exact double and fmod is exact for finite operands. References
        // computed at 60 digits; the drift rows' tolerance below is a few ULP, not a fudge factor.
        {.id = "sin at an exact multiple of a turn (deg)",
         .input = {&Calculator::sin, 360000.0, U::DEG, 0.0},
         .expected = 0.0},
        {.id = "cos at an exact multiple of a turn (grad)",
         .input = {&Calculator::cos, 360000.0, U::GRAD, 0.0},
         .expected = 1.0},
        {.id = "sin near a turn boundary",
         .input = {&Calculator::sin, 360020.0, U::DEG, kDriftTol},
         .expected = 0.34202014332566871},
        {.id = "sin of a large degree argument",
         .input = {&Calculator::sin, 123456789.0, U::DEG, kDriftTol},
         .expected = -0.15643446504023087},
        {.id = "sin of an argument past 1e15",
         .input = {&Calculator::sin, 1e15 + 45.0, U::DEG, kDriftTol},
         .expected = -0.57357643635104605},
    };
    for (const auto &tc : trig_tol_cases) {
        test_detail::with_case(ctx, std::string("real :: ") + tc.id, [&] {
            EXPECT_TRUE(
                ctx,
                approx((c.*tc.input.fn)(tc.input.a, tc.input.unit), tc.expected, tc.input.tol));
        });
    }

    // tan is undefined at every odd quarter turn. In degrees and grads that point is an exact
    // double (90, 100), so returning 1.633e16 for it is a wrong answer rather than an imprecise
    // one. In radians pi/2 is not representable, so no double argument lands on the pole and
    // there is nothing to detect here; the radian case is Task 4.
    // (tan(45, DEG) itself is already covered by the "tan degrees" row above.)
    const std::vector<RealThrowCase> tan_pole_cases = {
        {.id = "tan raises at a degree pole",
         .input = {&Calculator::tan, 90.0, U::DEG},
         .expected = {}},
        {.id = "tan raises at 270 degrees",
         .input = {&Calculator::tan, 270.0, U::DEG},
         .expected = {}},
        {.id = "tan raises at -90 degrees",
         .input = {&Calculator::tan, -90.0, U::DEG},
         .expected = {}},
        {.id = "tan raises past many full turns",
         .input = {&Calculator::tan, 360090.0, U::DEG},
         .expected = {}},
        {.id = "tan raises at a grad pole",
         .input = {&Calculator::tan, 100.0, U::GRAD},
         .expected = {}},
    };
    for (const auto &tc : tan_pole_cases) {
        test_detail::with_case(ctx, std::string("real :: ") + tc.id, [&] {
            EXPECT_THROWS(ctx, (c.*tc.input.fn)(tc.input.a, tc.input.unit));
        });
    }

    // Hyperbolic and inverse one-liners: no shared call signature (sinh takes no unit), so
    // each row supplies its own invocation.
    const std::vector<OneLinerCase> one_liner_cases = {
        {.id = "sinh zero",
         .input = {[](const Calculator &cc) { return cc.sinh(0.0); }, std::nullopt},
         .expected = 0.0},
        {.id = "asin degrees",
         .input = {[](const Calculator &cc) { return cc.asin(1.0, U::DEG); }, kDegTol},
         .expected = 90.0},
        {.id = "atan degrees",
         .input = {[](const Calculator &cc) { return cc.atan(1.0, U::DEG); }, kDegTol},
         .expected = 45.0},
    };
    for (const auto &tc : one_liner_cases) {
        test_detail::with_case(ctx, std::string("real :: ") + tc.id, [&] {
            const double got = tc.input.call(c);
            if (tc.input.eps) {
                EXPECT_TRUE(ctx, approx(got, tc.expected, *tc.input.eps));
            } else {
                EXPECT_EQ(ctx, got, tc.expected);
            }
        });
    }

    // Complex trig: the same tolerance whether approx()'s default was relied on or passed
    // explicitly, since kDefaultApproxEps already is 1e-12.
    constexpr double kComplexTol = 1e-12;
    const Z i(0.0, 1.0);
    const std::vector<ComplexCase> complex_cases = {
        {.id = "sin zero real", .input = {&Calculator::sin, Z(0.0, 0.0), true}, .expected = 0.0},
        {.id = "sin zero imag", .input = {&Calculator::sin, Z(0.0, 0.0), false}, .expected = 0.0},
        {.id = "cos zero real", .input = {&Calculator::cos, Z(0.0, 0.0), true}, .expected = 1.0},
        {.id = "cos zero imag", .input = {&Calculator::cos, Z(0.0, 0.0), false}, .expected = 0.0},
        {.id = "tan i real", .input = {&Calculator::tan, i, true}, .expected = 0.0},
        {.id = "tan i imag", .input = {&Calculator::tan, i, false}, .expected = std::tanh(1.0)},
    };
    for (const auto &tc : complex_cases) {
        test_detail::with_case(ctx, std::string("complex :: ") + tc.id, [&] {
            const Z got = (c.*tc.input.fn)(tc.input.a, U::RAD);
            const double part = tc.input.real_part ? got.real() : got.imag();
            EXPECT_TRUE(ctx, approx(part, tc.expected, kComplexTol));
        });
    }

    // Single-instance calls: each is its own kernel with no sibling of the same shape, so a
    // table would only add indirection.
    test_detail::with_case(ctx, "polar :: unit circle", [&] {
        const Z p = c.polar(90.0, U::DEG);
        EXPECT_TRUE(ctx, approx(std::abs(p), 1.0, 1e-12));
    });
    test_detail::with_case(ctx, "bigreal :: cos grad", [&] {
        EXPECT_TRUE(
            ctx, approx_big(c.cos(BigReal("200"), U::GRAD), BigReal("-1"), BigReal("1e-30")));
    });
    test_detail::with_case(ctx, "bigcomplex :: tan identity", [&] {
        const BigComplex bc_z("0", "1");
        EXPECT_TRUE(
            ctx, approx_big(c.tan(bc_z, U::RAD), c.sin(bc_z, U::RAD) / c.cos(bc_z, U::RAD)));
    });

    // BigReal kernels against python-flint at 50 digits. Boost measured right to 49 digits or
    // more on these (findings/bigreal-domain.md), so the tolerance is relative to the value.
    const BigReal big_rel_tol("1e-48");
    const auto big_close = [&](const BigReal &got, const char *expected) {
        const BigReal e(expected);
        return approx_big(got, e, big_rel_tol * boost::multiprecision::abs(e));
    };
    const std::vector<BigUnitCase> big_unit_cases = {
        {.id = "atan :: 3^40",
         .input = {&Calculator::atan, "12157665459056928801", U::RAD},
         .expected = "1.5707963267948966191490690582400518512857641156815"},
        {.id = "asin :: one half",
         .input = {&Calculator::asin, "0.5", U::RAD},
         .expected = "0.52359877559829887307710723054658381403286156656252"},
        {.id = "asin :: one half in degrees",
         .input = {&Calculator::asin, "0.5", U::DEG},
         .expected = "30"},
        {.id = "acos :: one half",
         .input = {&Calculator::acos, "0.5", U::RAD},
         .expected = "1.0471975511965977461542144610931676280657231331250"},
        // Past Boost's line, 1/eps: Boost's own sine is 0 or 1 there (#260).
        {.id = "sin :: 16e48",
         .input = {&Calculator::sin, "1.6e49", U::RAD},
         .expected = "0.94469284609871794186112331663496334366321338589823"},
        {.id = "sin :: 1e60",
         .input = {&Calculator::sin, "1e60", U::RAD},
         .expected = "0.83038976521934266466406178542132875664117585146307"},
        {.id = "cos :: 1e60",
         .input = {&Calculator::cos, "1e60", U::RAD},
         .expected = "-0.55718294824856670897291642059139899268913289606719"},
        {.id = "tan :: 1e60",
         .input = {&Calculator::tan, "1e60", U::RAD},
         .expected = "-1.4903359261613561946874765171973307646050131619834"},
        {.id = "sin :: 1e71",
         .input = {&Calculator::sin, "1e71", U::RAD},
         .expected = "-0.99644574104414898731497705902023989943382425196741"},
        // A turn first, as the double arm reduces: 10^60 is 280 degrees and 0 grads past turns.
        {.id = "sin :: 1e60 in degrees",
         .input = {&Calculator::sin, "1e60", U::DEG},
         .expected = "-0.98480775301220805936674302458952301367064325171984"},
        {.id = "sin :: 1e60+100 in grads",
         .input =
             {&Calculator::sin,
              "1000000000000000000000000000000000000000000000000000000000100",
              U::GRAD},
         .expected = "1"},
    };
    for (const auto &tc : big_unit_cases) {
        test_detail::with_case(ctx, std::string("bigreal :: ") + tc.id, [&] {
            EXPECT_TRUE(
                ctx, big_close((c.*tc.input.fn)(BigReal(tc.input.x), tc.input.unit), tc.expected));
        });
    }
    const std::vector<BigCase> big_cases = {
        {.id = "sinh :: 40",
         .input = {&Calculator::sinh, "40"},
         .expected = "117692633418509992.70394995537451740013025868098148"},
        {.id = "cosh :: 40",
         .input = {&Calculator::cosh, "40"},
         .expected = "117692633418509992.70394995537451740437861293627307"},
        {.id = "tanh :: one half",
         .input = {&Calculator::tanh, "0.5"},
         .expected = "0.46211715726000975850231848364367254873028928033011"},
        {.id = "asinh :: 3^40",
         .input = {&Calculator::asinh, "12157665459056928801"},
         .expected = "44.637638727284332965227041598359204753976813821196"},
        {.id = "acosh :: 3^40",
         .input = {&Calculator::acosh, "12157665459056928801"},
         .expected = "44.637638727284332965227041598359204753973431073345"},
        {.id = "atanh :: one half",
         .input = {&Calculator::atanh, "0.5"},
         .expected = "0.54930614433405484569762261846126285232374527891137"},
    };
    for (const auto &tc : big_cases) {
        test_detail::with_case(ctx, std::string("bigreal :: ") + tc.id, [&] {
            EXPECT_TRUE(ctx, big_close((c.*tc.input.fn)(BigReal(tc.input.x)), tc.expected));
        });
    }
    // The only BigReal kernel that returns a BigComplex, so it fits neither table.
    // polar takes the same step as sin and cos, past Boost's line and modulo a turn.
    struct PolarCase {
        const char *id;
        const char *input;
        Calculator::AngleUnit unit;
        const char *cos;
        const char *sin;
    };
    const std::vector<PolarCase> polar_cases = {
        {.id = "3^40",
         .input = "12157665459056928801",
         .unit = U::RAD,
         .cos = "-0.79395154561310137945025714164232995555222171688787",
         .sin = "-0.60798103853538672650605094618831138931943084400439"},
        {.id = "1e60",
         .input = "1e60",
         .unit = U::RAD,
         .cos = "-0.55718294824856670897291642059139899268913289606719",
         .sin = "0.83038976521934266466406178542132875664117585146307"},
        {.id = "1e60 in degrees",
         .input = "1e60",
         .unit = U::DEG,
         .cos = "0.17364817766693034885171662676931479600037567718407",
         .sin = "-0.98480775301220805936674302458952301367064325171984"},
    };
    for (const auto &tc : polar_cases) {
        test_detail::with_case(ctx, std::string("bigreal :: polar of ") + tc.id, [&] {
            const BigComplex z = c.polar(BigReal(tc.input), tc.unit);
            EXPECT_TRUE(
                ctx, big_close(BigReal(z.real()), tc.cos) && big_close(BigReal(z.imag()), tc.sin));
        });
    }

    // calc_detail::wide_sin_cos against python-flint at 50 digits: an integer past 10^72 at each
    // width of its ladder (512, 4096, past 4096 bits), and its sign by parity.
    struct WideCase {
        const char *id;
        int sign;
        unsigned ten;
        const char *sin;
        const char *cos;
    };
    const std::vector<WideCase> wide_cases = {
        {.id = "10^75",
         .sign = 1,
         .ten = 75,
         .sin = "0.98915122516842896728603477898107725702195701083192",
         .cos = "0.14690082963617304342776407256130049604717259289688"},
        {.id = "-10^75",
         .sign = -1,
         .ten = 75,
         .sin = "-0.98915122516842896728603477898107725702195701083192",
         .cos = "0.14690082963617304342776407256130049604717259289688"},
        {.id = "10^400",
         .sign = 1,
         .ten = 400,
         .sin = "-0.99853823198309772291615928069189819569651330348634",
         .cos = "-0.054049970102390581728124336218853050044319132461052"},
        {.id = "10^4900",
         .sign = 1,
         .ten = 4900,
         .sin = "-0.60217379350574447641480121407209634915029920367512",
         .cos = "0.79836503080664862712645413595666062123702842751217"},
    };
    for (const auto &tc : wide_cases) {
        test_detail::with_case(ctx, std::string("wide_sin_cos :: ") + tc.id, [&] {
            using BigInt = boost::multiprecision::cpp_int;
            const auto [sin, cos] =
                calc_detail::wide_sin_cos(tc.sign * boost::multiprecision::pow(BigInt(10), tc.ten));
            EXPECT_TRUE(ctx, big_close(sin, tc.sin) && big_close(cos, tc.cos));
        });
    }
    // The BigReal overload, a held value with a fraction: a signature of its own.
    test_detail::with_case(ctx, "wide_sin_cos :: held 10^60/7", [&] {
        const auto [sin, cos] = calc_detail::wide_sin_cos(BigReal(
            "142857142857142857142857142857142857142857142857142857142857.1428571428571428"));
        EXPECT_TRUE(
            ctx,
            big_close(sin, "0.93434778309374409596004202601444174395337467295334") &&
                big_close(cos, "0.35636248431590794281280906235007814752657274058093"));
    });

    // 10^20+170 degrees is 90 past whole turns: a pole, as tan(90) is in the double arm.
    test_detail::with_case(ctx, "bigreal :: tan at a quarter turn past whole turns", [&] {
        EXPECT_THROWS(ctx, c.tan(BigReal("100000000000000000170"), U::DEG));
    });
    // Past 10^72 a BigReal is no integer the wide reduction can trust, and inf is none at all:
    // Boost's own answer stands.
    test_detail::with_case(ctx, "bigreal :: sin of inf is Boost's nan", [&] {
        EXPECT_TRUE(ctx, boost::multiprecision::isnan(c.sin(BigReal("inf"), U::RAD)));
    });

    // BigComplex kernels against python-flint at 50 digits, each part within its own
    // magnitude: atanh(1e400) has a real part of 1e-400 beside an imaginary part of pi/2. The
    // cut rows (a zero imaginary part outside the real domain) take its upper side, as the
    // double arm does.
    using BF = boost::multiprecision::cpp_bin_float_50;
    const BF cx_rel_tol("1e-45");
    // An infinite part (the pole atan(i)) has no relative error, so it matches by equality.
    const auto part_close = [&](const BF &got, const BF &expected) {
        return got == expected || boost::multiprecision::abs(got - expected) <=
                                      cx_rel_tol * boost::multiprecision::abs(expected);
    };
    const auto cx_close = [&](const BigComplex &got, const BigCxParts &expected) {
        return part_close(got.real(), BF(expected.re)) && part_close(got.imag(), BF(expected.im));
    };
    const std::vector<BigCxUnitCase> big_cx_unit_cases = {
        {.id = "asin :: 2+i",
         .input = {&Calculator::asin, "2", "1", U::RAD},
         .expected =
             {"1.0634400235777520561894919970895510028518424086279",
              "1.4693517443681852732558443173616476167878033573348"}},
        {.id = "acos :: 2+i",
         .input = {&Calculator::acos, "2", "1", U::RAD},
         .expected =
             {"0.50735630321714456304182969455020043924674229105965",
              "-1.4693517443681852732558443173616476167878033573348"}},
        {.id = "atan :: 2+i",
         .input = {&Calculator::atan, "2", "1", U::RAD},
         .expected =
             {"1.1780972450961724644234912687298135815739385247657",
              "0.17328679513998632735430803036454414201887503359006"}},
        {.id = "asin :: cut at 2",
         .input = {&Calculator::asin, "2", "0", U::RAD},
         .expected =
             {"1.5707963267948966192313216916397514420985846996876",
              "1.3169578969248167086250463473079684440269819714675"}},
        {.id = "asin :: cut at -2",
         .input = {&Calculator::asin, "-2", "0", U::RAD},
         .expected =
             {"-1.5707963267948966192313216916397514420985846996876",
              "1.3169578969248167086250463473079684440269819714675"}},
        {.id = "asin :: cut at 1e400 in degrees",
         .input = {&Calculator::asin, "1e400", "0", U::DEG},
         .expected = {"90", "52811.077527346274629652056955007576296084385343328"}},
        {.id = "acos :: cut at 2",
         .input = {&Calculator::acos, "2", "0", U::RAD},
         .expected = {"0", "-1.3169578969248167086250463473079684440269819714675"}},
        {.id = "acos :: cut at -2",
         .input = {&Calculator::acos, "-2", "0", U::RAD},
         .expected =
             {"3.1415926535897932384626433832795028841971693993751",
              "-1.3169578969248167086250463473079684440269819714675"}},
        // Off the cut with a large real part, where Boost's textbook formulas cancel.
        {.id = "asin :: 1e20+i",
         .input = {&Calculator::asin, "1e20", "1", U::RAD},
         .expected =
             {"1.5707963267948966192213216916397514420985846996876",
              "46.744849040440858989777061215145460720097554906936"}},
        {.id = "asin :: 1e30+i",
         .input = {&Calculator::asin, "1e30", "1", U::RAD},
         .expected =
             {"1.5707963267948966192313216916387514420985846996876",
              "69.770699970381315829956975761989102796108544793223"}},
        {.id = "acos :: 1e20+i",
         .input = {&Calculator::acos, "1e20", "1", U::RAD},
         .expected =
             {"1.0000000000000000000000000000000000000000166666667e-20",
              "-46.744849040440858989777061215145460720097554906936"}},
        {.id = "atan :: the pole i",
         .input = {&Calculator::atan, "0", "1", U::RAD},
         .expected = {"0", "inf"}},
        {.id = "polar :: 2+i",
         .input = {&Calculator::polar, "2", "1", U::RAD},
         .expected =
             {"-0.15309186567422629125834611841376286831184622646934",
              "0.33451182923926224842205082598376135540570473757314"}},
        {.id = "atan :: 1e400i",
         .input = {&Calculator::atan, "0", "1e400", U::RAD},
         .expected = {"1.5707963267948966192313216916397514420985846996876", "1e-400"}},
    };
    for (const auto &tc : big_cx_unit_cases) {
        test_detail::with_case(ctx, std::string("bigcomplex :: ") + tc.id, [&] {
            const BigComplex z(tc.input.re, tc.input.im);
            EXPECT_TRUE(ctx, cx_close((c.*tc.input.fn)(z, tc.input.unit), tc.expected));
        });
    }
    const std::vector<BigCxCase> big_cx_cases = {
        {.id = "sinh :: 2+i",
         .input = {&Calculator::sinh, "2", "1"},
         .expected =
             {"1.9596010414216058970703520499893582784363201601846",
              "3.1657785132161681467407346171919055383791107678915"}},
        {.id = "cosh :: 2+i",
         .input = {&Calculator::cosh, "2", "1"},
         .expected =
             {"2.0327230070196655294363434484995142637319904066388",
              "3.0518977991518000575121156868951054528884376177333"}},
        {.id = "tanh :: 2+i",
         .input = {&Calculator::tanh, "2", "1"},
         .expected =
             {"1.0147936161466335681170541754179676141632174711235",
              "0.033812826079896690284370559725287301640187669330756"}},
        {.id = "asinh :: 2+i",
         .input = {&Calculator::asinh, "2", "1"},
         .expected =
             {"1.5285709194809981612724561847936733932886832962359",
              "0.42707858639247612548064688331895685930333615088099"}},
        {.id = "acosh :: 2+i",
         .input = {&Calculator::acosh, "2", "1"},
         .expected =
             {"1.4693517443681852732558443173616476167878033573348",
              "0.50735630321714456304182969455020043924674229105965"}},
        {.id = "atanh :: 2+i",
         .input = {&Calculator::atanh, "2", "1"},
         .expected =
             {"0.40235947810852509365018983330654690988140033856713",
              "1.3389725222944935611241935759091442410843161725445"}},
        {.id = "acosh :: cut at one half",
         .input = {&Calculator::acosh, "0.5", "0"},
         .expected = {"0", "1.0471975511965977461542144610931676280657231331250"}},
        {.id = "acosh :: cut at -2",
         .input = {&Calculator::acosh, "-2", "0"},
         .expected =
             {"1.3169578969248167086250463473079684440269819714675",
              "3.1415926535897932384626433832795028841971693993751"}},
        {.id = "atanh :: cut at 2",
         .input = {&Calculator::atanh, "2", "0"},
         .expected =
             {"0.54930614433405484569762261846126285232374527891137",
              "1.5707963267948966192313216916397514420985846996876"}},
        {.id = "atanh :: cut at -2",
         .input = {&Calculator::atanh, "-2", "0"},
         .expected =
             {"-0.54930614433405484569762261846126285232374527891137",
              "1.5707963267948966192313216916397514420985846996876"}},
        {.id = "atanh :: cut at 1e400 keeps its tiny real part",
         .input = {&Calculator::atanh, "1e400", "0"},
         .expected = {"1e-400", "1.5707963267948966192313216916397514420985846996876"}},
        // Off the cut, where Boost's textbook formulas cancel; asinh's own cut is the
        // imaginary axis, taken on the double arm's side.
        {.id = "asinh :: -1e400+i",
         .input = {&Calculator::asinh, "-1e400", "1"},
         .expected = {"-921.72718437817821891661381399520385960851609558587", "1e-400"}},
        {.id = "asinh :: cut at -2i",
         .input = {&Calculator::asinh, "0", "-2"},
         .expected =
             {"1.3169578969248167086250463473079684440269819714675",
              "-1.5707963267948966192313216916397514420985846996876"}},
        {.id = "acosh :: 1e-400i",
         .input = {&Calculator::acosh, "0", "1e-400"},
         .expected = {"1e-400", "1.5707963267948966192313216916397514420985846996876"}},
        {.id = "atanh :: 1e400+i",
         .input = {&Calculator::atanh, "1e400", "1"},
         .expected = {"1e-400", "1.5707963267948966192313216916397514420985846996876"}},
        {.id = "tanh :: 1e20+i is one, its imaginary part below the range",
         .input = {&Calculator::tanh, "1e20", "1"},
         .expected = {"1", "0"}},
        {.id = "tanh :: 2+1e5i",
         .input = {&Calculator::tanh, "2", "1e5"},
         .expected =
             {"0.96411463008011100529042529250500139490806333694749",
              "-0.0025242955859386733809329045770464437782261061486681"}},
    };
    for (const auto &tc : big_cx_cases) {
        test_detail::with_case(ctx, std::string("bigcomplex :: ") + tc.id, [&] {
            const BigComplex z(tc.input.re, tc.input.im);
            EXPECT_TRUE(ctx, cx_close((c.*tc.input.fn)(z), tc.expected));
        });
    }

    // half_turns: a degrees/grads argument in half turns, so the angle is pi*t. Radians go
    // through a different exact test entirely (scalar_half_turns's own pi-coefficient check,
    // see the "scalar_half_turns :: reads a scalar per unit" case in test_eval.cpp, which
    // covers radians' one exact case: zero), so this table only has DEG/GRAD rows.
    constexpr std::int64_t kMin = (std::numeric_limits<std::int64_t>::min)();
    const std::vector<HalfTurnCase> half_turn_cases = {
        {.id = "30 degrees", .input = {Rational(30), U::DEG}, .expected = Rational(1, 6)},
        {.id = "180 degrees", .input = {Rational(180), U::DEG}, .expected = Rational(1)},
        {.id = "50 grad", .input = {Rational(50), U::GRAD}, .expected = Rational(1, 4)},
        // A denominator this large, coprime to 180, would overflow int64 in the reduction; the
        // guard must decline instead of dividing into undefined behaviour.
        {.id = "a denominator too large to reduce declines",
         .input = {Rational(7, 51240955760304311), U::DEG},
         .expected = std::nullopt},
        // A large numerator alone is fine: the guard must not be over-broad.
        {.id = "a large numerator alone is fine",
         .input = {Rational(360000), U::DEG},
         .expected = Rational(2000)},
        // rational_div_overflows used to hand an INT64_MIN numerator straight to std::gcd,
        // which is UB there (libstdc++ asserts and aborts the process); it must decline
        // instead, since there is no exact quotient to report for a numerator this size anyway.
        {.id = "an INT64_MIN numerator declines in degrees",
         .input = {Rational(kMin), U::DEG},
         .expected = std::nullopt},
        {.id = "an INT64_MIN numerator declines in grad",
         .input = {Rational(kMin), U::GRAD},
         .expected = std::nullopt},
    };
    for (const auto &tc : half_turn_cases) {
        test_detail::with_case(ctx, std::string("half_turns :: ") + tc.id, [&] {
            const auto got = c.half_turns(tc.input.t, tc.input.unit);
            EXPECT_EQ(ctx, got.has_value(), tc.expected.has_value());
            if (tc.expected.has_value()) {
                EXPECT_EQ(ctx, *got, *tc.expected);
            }
        });
    }

    // Niven's theorem: at a rational multiple of pi, sine and cosine are rational only at
    // 0, +-1/2, +-1. The value rows below are that theorem, and are all of its points.
    const std::vector<ExactTurnCase> exact_turn_cases = {
        {.id = "sin at 1/6", .input = {F::Sin, Rational(1, 6)}, .expected = Rational(1, 2)},
        {.id = "sin at 5/6", .input = {F::Sin, Rational(5, 6)}, .expected = Rational(1, 2)},
        {.id = "sin at 7/6", .input = {F::Sin, Rational(7, 6)}, .expected = Rational(-1, 2)},
        {.id = "sin at 11/6", .input = {F::Sin, Rational(11, 6)}, .expected = Rational(-1, 2)},
        {.id = "sin at 1/2", .input = {F::Sin, Rational(1, 2)}, .expected = Rational(1)},
        {.id = "sin at 3/2", .input = {F::Sin, Rational(3, 2)}, .expected = Rational(-1)},
        {.id = "sin at 1", .input = {F::Sin, Rational(1)}, .expected = Rational(0)},
        {.id = "sin at 2000", .input = {F::Sin, Rational(2000)}, .expected = Rational(0)},
        {.id = "cos at 1", .input = {F::Cos, Rational(1)}, .expected = Rational(-1)},
        {.id = "cos at 0", .input = {F::Cos, Rational(0)}, .expected = Rational(1)},
        {.id = "cos at 1/2", .input = {F::Cos, Rational(1, 2)}, .expected = Rational(0)},
        {.id = "cos at 1/3", .input = {F::Cos, Rational(1, 3)}, .expected = Rational(1, 2)},
        {.id = "cos at 2/3", .input = {F::Cos, Rational(2, 3)}, .expected = Rational(-1, 2)},
        {.id = "tan at 1/4", .input = {F::Tan, Rational(1, 4)}, .expected = Rational(1)},
        {.id = "tan at 3/4", .input = {F::Tan, Rational(3, 4)}, .expected = Rational(-1)},
        {.id = "tan at 1", .input = {F::Tan, Rational(1)}, .expected = Rational(0)},
        // Irrational values are absent by design: sine at q=4 is sqrt(2)/2, cosine at q=6 is
        // sqrt(3)/2. A miss is nullopt, not a raise, so the caller can simply fall through.
        {.id = "sin at 1/4 is irrational",
         .input = {F::Sin, Rational(1, 4)},
         .expected = std::nullopt},
        {.id = "cos at 1/6 is irrational",
         .input = {F::Cos, Rational(1, 6)},
         .expected = std::nullopt},
        {.id = "sin at 1/9 is irrational",
         .input = {F::Sin, Rational(1, 9)},
         .expected = std::nullopt},
    };
    for (const auto &tc : exact_turn_cases) {
        test_detail::with_case(ctx, std::string("exact_half_turns :: ") + tc.id, [&] {
            const auto got = c.exact_half_turns(tc.input.fn, tc.input.t);
            EXPECT_EQ(ctx, got.has_value(), tc.expected.has_value());
            if (tc.expected.has_value()) {
                EXPECT_EQ(ctx, *got, *tc.expected);
            }
        });
    }

    // A tan pole is the one case that raises: it has no value at all.
    const std::vector<ExactTurnThrowCase> exact_turn_throw_cases = {
        {.id = "tan at 1/2", .input = {F::Tan, Rational(1, 2)}, .expected = {}},
        {.id = "tan at 3/2", .input = {F::Tan, Rational(3, 2)}, .expected = {}},
    };
    for (const auto &tc : exact_turn_throw_cases) {
        test_detail::with_case(ctx, std::string("exact_half_turns :: ") + tc.id, [&] {
            EXPECT_THROWS(ctx, c.exact_half_turns(tc.input.fn, tc.input.t));
        });
    }

    // A large multiple of pi has no Niven value, but it is the product pi*t that drifts, not the
    // sine. Folding t into the first quadrant first is exact rational arithmetic, so only a
    // small product is ever formed. References computed at 60 digits.
    //
    // The headroom rows below push the same fold past calc_detail::half_turn_fold_overflows's
    // bound (a quarter of int64's range): the int64 fold would form 2*p near 2*INT64_MAX here and
    // wrap. This is the scale the int256_t fallback exists for; without it these cases would fail
    // silently if the fold were ever "simplified" back to plain int64. References computed with
    // mpmath at 60 digits (sin/cos of pi/INT64_MAX and pi*(INT64_MAX-1)/INT64_MAX), not derived
    // from this implementation. The cos rows land on an exact double, hence eps 0.
    constexpr double kFoldTol = 1e-15;
    constexpr std::int64_t kMax = (std::numeric_limits<std::int64_t>::max)();
    // t = 1/INT64_MAX: numerator small, denominator at the very top of int64's range.
    const Rational tiny(1, kMax);
    // t = (INT64_MAX - 1)/INT64_MAX: numerator and denominator both near INT64_MAX, and still
    // coprime since they are consecutive integers, so the denominator survives Rational's own
    // reduction. This is pi minus the same tiny angle, so sin agrees with tiny's and cos flips
    // sign.
    const Rational near_pi(kMax - 1, kMax);
    const std::vector<RealTurnCase> real_turn_cases = {
        {.id = "sin at 1/5",
         .input = {F::Sin, Rational(1, 5), kFoldTol},
         .expected = 0.58778525229247313},
        {.id = "sin at 2001/5 folds the same as 1/5",
         .input = {F::Sin, Rational(2001, 5), kFoldTol},
         .expected = 0.58778525229247313},
        {.id = "cos at 1/5",
         .input = {F::Cos, Rational(1, 5), kFoldTol},
         .expected = 0.80901699437494742},
        {.id = "sin at 4/5",
         .input = {F::Sin, Rational(4, 5), kFoldTol},
         .expected = 0.58778525229247313},
        {.id = "sin at 6/5",
         .input = {F::Sin, Rational(6, 5), kFoldTol},
         .expected = -0.58778525229247313},
        {.id = "tan at 1/5",
         .input = {F::Tan, Rational(1, 5), kFoldTol},
         .expected = 0.72654252800536088},
        {.id = "sin at the tiny end of headroom",
         .input = {F::Sin, tiny, 1e-33},
         .expected = 3.4061215800865545e-19},
        {.id = "cos at the tiny end of headroom", .input = {F::Cos, tiny, 0.0}, .expected = 1.0},
        {.id = "sin near pi at the far end of headroom",
         .input = {F::Sin, near_pi, 1e-33},
         .expected = 3.4061215800865545e-19},
        {.id = "cos near pi at the far end of headroom",
         .input = {F::Cos, near_pi, 0.0},
         .expected = -1.0},
    };
    for (const auto &tc : real_turn_cases) {
        test_detail::with_case(ctx, std::string("real_half_turns :: ") + tc.id, [&] {
            EXPECT_TRUE(
                ctx, approx(c.real_half_turns(tc.input.fn, tc.input.t), tc.expected, tc.input.eps));
        });
    }
}
