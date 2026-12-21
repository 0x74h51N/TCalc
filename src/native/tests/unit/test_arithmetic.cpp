#include "calc/pub/calculator.hpp"
#include "internal/test_helpers.hpp"
#include "value.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

void unit_arithmetic(TestContext &ctx) {
    Calculator c;
    using Z = Calculator::Complex;

    // Real arithmetic
    TEST_CASE(ctx, "real :: add", { EXPECT_EQ(ctx, c.add(2.0, 3.0), 5.0); });
    TEST_CASE(ctx, "real :: sub", { EXPECT_EQ(ctx, c.sub(2.0, 3.0), -1.0); });
    TEST_CASE(ctx, "real :: mul", { EXPECT_EQ(ctx, c.mul(2.0, 3.0), 6.0); });
    TEST_CASE(ctx, "real :: div", { EXPECT_EQ(ctx, c.div(6.0, 3.0), 2.0); });
    TEST_CASE(ctx, "real :: div zero throws", { EXPECT_THROWS(ctx, c.div(1.0, 0.0)); });

    TEST_CASE(ctx, "real :: mod", { EXPECT_EQ(ctx, c.mod(8.0, 3.0), 2.0); });
    TEST_CASE(ctx, "real :: mod negative", { EXPECT_EQ(ctx, c.mod(-8.0, 3.0), -2.0); });
    TEST_CASE(ctx, "real :: mod zero throws", { EXPECT_THROWS(ctx, c.mod(1.0, 0.0)); });

    TEST_CASE(ctx, "real :: intdiv round down", { EXPECT_EQ(ctx, c.intdiv(5.9, 2.0), 2LL); });
    TEST_CASE(ctx, "real :: intdiv exact", { EXPECT_EQ(ctx, c.intdiv(5.0, 2.0), 2LL); });
    TEST_CASE(ctx, "real :: intdiv negative a", { EXPECT_EQ(ctx, c.intdiv(-5.9, 2.0), -2LL); });
    TEST_CASE(
        ctx, "real :: intdiv negative a exact", { EXPECT_EQ(ctx, c.intdiv(-5.0, 2.0), -2LL); });
    TEST_CASE(ctx, "real :: intdiv negative b", { EXPECT_EQ(ctx, c.intdiv(5.9, -2.0), -2LL); });
    TEST_CASE(ctx, "real :: intdiv negative both", { EXPECT_EQ(ctx, c.intdiv(-5.9, -2.0), 2LL); });
    TEST_CASE(ctx, "real :: intdiv non integer b", { EXPECT_EQ(ctx, c.intdiv(5.0, 2.5), 2LL); });
    TEST_CASE(ctx, "real :: intdiv zero throws", { EXPECT_THROWS(ctx, c.intdiv(1.0, 0.0)); });

    // Complex arithmetic
    const Z i(0.0, 1.0);
    TEST_CASE(
        ctx, "complex :: add", { EXPECT_EQ(ctx, c.add(Z(1.0, 2.0), Z(3.0, 4.0)), Z(4.0, 6.0)); });
    TEST_CASE(ctx, "complex :: mul i squared", { EXPECT_EQ(ctx, c.mul(i, i), Z(-1.0, 0.0)); });
    TEST_CASE(ctx, "complex :: div zero throws", {
        EXPECT_THROWS(ctx, c.div(Z(1.0, 0.0), Z(0.0, 0.0)));
    });

    // BigReal arithmetic
    const BigReal a("1.5");
    const BigReal b("2.0");
    TEST_CASE(ctx, "bigreal :: add", { EXPECT_EQ(ctx, c.add(a, b), BigReal("3.5")); });
    TEST_CASE(ctx, "bigreal :: mul", { EXPECT_EQ(ctx, c.mul(a, b), BigReal("3.0")); });
    TEST_CASE(ctx, "bigreal :: intdiv round down", {
        EXPECT_EQ(ctx, c.intdiv(BigReal("5.9"), BigReal("2.0")), BigReal("2"));
    });
    TEST_CASE(ctx, "bigreal :: intdiv negative", {
        EXPECT_EQ(ctx, c.intdiv(BigReal("-5"), BigReal("2")), BigReal("-2"));
    });
    TEST_CASE(ctx, "bigreal :: div zero throws", {
        EXPECT_THROWS(ctx, c.div(BigReal("1.0"), BigReal("0.0")));
    });
    TEST_CASE(ctx, "bigreal :: mod negative", {
        EXPECT_EQ(ctx, c.mod(BigReal("-8.5"), BigReal("2.5")), BigReal("-1.0"));
    });
    // An exact division used to come back as the divisor itself.
    TEST_CASE(ctx, "bigreal :: mod exact division", {
        EXPECT_EQ(ctx, c.mod(BigReal("93"), BigReal("3")), BigReal("0"));
    });
    TEST_CASE(ctx, "bigreal :: mod exact division negative a", {
        EXPECT_EQ(ctx, c.mod(BigReal("-93"), BigReal("3")), BigReal("0"));
    });
    TEST_CASE(ctx, "bigreal :: mod exact division negative b", {
        EXPECT_EQ(ctx, c.mod(BigReal("93"), BigReal("-3")), BigReal("0"));
    });
    TEST_CASE(ctx, "bigreal :: mod exact division fractional", {
        EXPECT_EQ(ctx, c.mod(BigReal("9.6"), BigReal("1.2")), BigReal("0"));
    });
    TEST_CASE(ctx, "bigreal :: intdiv exact division", {
        EXPECT_EQ(ctx, c.intdiv(BigReal("93"), BigReal("3")), BigReal("31"));
    });
    TEST_CASE(ctx, "bigreal :: intdiv exact division negative", {
        EXPECT_EQ(ctx, c.intdiv(BigReal("-93"), BigReal("3")), BigReal("-31"));
    });
    TEST_CASE(ctx, "bigreal :: intdiv exact division fractional", {
        EXPECT_EQ(ctx, c.intdiv(BigReal("9.6"), BigReal("1.2")), BigReal("8"));
    });

    // Integer extraction on values that are exactly an integer at the 50 digits BigReal
    // advertises but sit just under it in the guard digits it keeps internally.
    struct IntPartCase {
        const char *id;
        BigReal input;
        const char *trunc;
        const char *floor;
        const char *ceil;
    };
    const BigReal third = BigReal("1") / BigReal("3");
    const std::vector<IntPartCase> int_part_cases = {
        {"exact big quotient", BigReal("9e400") / BigReal("3e400"), "3", "3", "3"},
        {"exact quotient", BigReal("93") / BigReal("3"), "31", "31", "31"},
        {"quotient times its divisor", third * BigReal("3"), "1", "1", "1"},
        {"negative product", -(third * BigReal("3")), "-1", "-1", "-1"},
        // A large magnitude leaves a correspondingly large residue, 6.7e-9 here, so the
        // threshold has to scale with the value rather than being a fixed epsilon.
        {"large magnitude",
         (BigReal("1e60") / BigReal("3")) * BigReal("3"),
         "1e60",
         "1e60",
         "1e60"},
        {"a half past the promised digits",
         BigReal("1e60") + BigReal("0.5"),
         "1e60",
         "1e60",
         "1000000000000000000000000000000000000000000000000000000000001"},
        {"a plain fraction", BigReal("2.7"), "2", "2", "3"},
        {"a negative fraction", BigReal("-2.7"), "-2", "-3", "-2"},
        {"an integer", BigReal("3"), "3", "3", "3"},
        {"zero", BigReal("0"), "0", "0", "0"},
        {"below one", BigReal("1e-60"), "0", "0", "1"},
        {"above minus one", BigReal("-1e-60"), "0", "-1", "0"},
    };

    for (const auto &tc : int_part_cases) {
        test_detail::with_case(ctx, std::string("bigreal :: trunc :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, c.trunc(tc.input), BigReal(tc.trunc));
        });
        test_detail::with_case(ctx, std::string("bigreal :: floor :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, c.floor(tc.input), BigReal(tc.floor));
        });
        test_detail::with_case(ctx, std::string("bigreal :: ceil :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, c.ceil(tc.input), BigReal(tc.ceil));
        });
    }

    // Boost divides as x * (1/y), so an exact quotient came out under itself (#288).
    struct BigDivCase {
        const char *id;
        BigReal x;
        BigReal y;
        BigReal expected;
    };
    const std::vector<BigDivCase> big_div_cases = {
        {.id = "exact integer",
         .x = BigReal("12157665459056928801"),
         .y = BigReal("4052555153018976267"),
         .expected = BigReal("3")},
        {.id = "exact half",
         .x = BigReal("22539340290692258087863249"),
         .y = BigReal("6439811511626359453675214"),
         .expected = BigReal("3.5")},
        {.id = "exact under one",
         .x = BigReal("8105110306037952534"),
         .y = BigReal("16210220612075905068"),
         .expected = BigReal("0.5")},
        {.id = "exact past int64",
         .x = BigReal("147808829414345923316083210206383297601"),
         .y = BigReal("12157665459056928801"),
         .expected = BigReal("12157665459056928801")},
        {.id = "negative divisor",
         .x = BigReal("12157665459056928801"),
         .y = BigReal("-4052555153018976267"),
         .expected = BigReal("-3")},
        {.id = "fraction past the promised digits",
         .x = BigReal("2000000000000000000000000000000000000000000000000000000000001"),
         .y = BigReal("2"),
         .expected = BigReal("1000000000000000000000000000000000000000000000000000000000000.5")},
        {.id = "near the held digits",
         .x = BigReal("3e71"),
         .y = BigReal("1e71"),
         .expected = BigReal("3")},
        {.id = "near the held digits, not whole",
         .x = BigReal("300000000000000000000000000000000000000000000000000000000000000000000001"),
         .y = BigReal("1e71"),
         .expected =
             BigReal("3.00000000000000000000000000000000000000000000000000000000000000000000001")},
        {.id = "zero dividend",
         .x = BigReal("0"),
         .y = BigReal("12157665459056928801"),
         .expected = BigReal("0")},
        {.id = "exact 1 over 2^63 (#303)",
         .x = BigReal("1"),
         .y = BigReal("9223372036854775808"),
         .expected = BigReal("1.08420217248550443400745280086994171142578125e-19")},
        {.id = "exact 1 over 2^40 (#303)",
         .x = BigReal("1"),
         .y = BigReal("1099511627776"),
         .expected = BigReal("9.094947017729282379150390625e-13")},
        {.id = "exact 1+1e-63 over 1 stays un-snapped (#303)",
         .x = BigReal("1.000000000000000000000000000000000000000000000000000000000000001"),
         .y = BigReal("1"),
         .expected = BigReal("1.000000000000000000000000000000000000000000000000000000000000001")},
        {.id = "exact 2*10^62+1 over 2 stays un-snapped (#303)",
         .x = BigReal("200000000000000000000000000000000000000000000000000000000000001"),
         .y = BigReal("2"),
         .expected = BigReal("100000000000000000000000000000000000000000000000000000000000000.5")},
        // Not text: the row says an inexact quotient is Boost's own, unchanged.
        {.id = "inexact stays Boost's",
         .x = BigReal("1"),
         .y = BigReal("7"),
         .expected = BigReal("1") / BigReal("7")},
    };
    for (const auto &tc : big_div_cases) {
        test_detail::with_case(ctx, std::string("bigreal :: div ") + tc.id, [&] {
            EXPECT_EQ(ctx, c.div(tc.x, tc.y), tc.expected);
        });
    }

    // Exact double-reciprocals and negative integer BigReal powers under Boost 1.85+ (#303).
    TEST_CASE(ctx, "bigreal :: div double reciprocal of 6e18 (#303)", {
        const BigReal inv = c.div(BigReal(1), BigReal("6000000000000000000"));
        EXPECT_EQ(ctx, c.div(BigReal(1), inv), BigReal("6000000000000000000"));
    });
    TEST_CASE(ctx, "bigreal :: pow negative integer exponents exact (#303)", {
        const BigReal p1 = c.pow(BigReal("-9223372036854775808"), BigReal(-1));
        EXPECT_EQ(ctx, p1, BigReal("-1.08420217248550443400745280086994171142578125e-19"));
        const BigReal five20 = c.pow(BigReal(5), BigReal(20));
        const BigReal five40 = c.pow(BigReal(5), BigReal(40));
        EXPECT_EQ(ctx, c.pow(five20, BigReal(-2)) - c.div(BigReal(1), five40), BigReal(0));
        EXPECT_EQ(ctx, c.pow(BigReal(-2), BigReal(-2)), BigReal("0.25"));
        EXPECT_EQ(ctx, c.pow(BigReal(-2), BigReal(-3)), BigReal("-0.125"));
        EXPECT_EQ(ctx, c.pow(BigReal(2), BigReal("-1e20")), BigReal(0));
        EXPECT_EQ(ctx, c.pow(BigReal(2), -std::numeric_limits<BigReal>::infinity()), BigReal(0));
    });
    // The BigInt arm: an exact integer, or a refusal apply's catch reads.
    using BigIntFn = BigInt (Calculator::*)(const BigInt &, const BigInt &) const;
    struct BigIntCase {
        const char *id;
        BigIntFn fn;
        BigInt x;
        BigInt y;
        BigInt expected;
    };
    const auto add = static_cast<BigIntFn>(&Calculator::add);
    const auto sub = static_cast<BigIntFn>(&Calculator::sub);
    const auto mul = static_cast<BigIntFn>(&Calculator::mul);
    const auto div = static_cast<BigIntFn>(&Calculator::div);
    const auto intdiv = static_cast<BigIntFn>(&Calculator::intdiv);
    const auto mod = static_cast<BigIntFn>(&Calculator::mod);
    const auto pow = static_cast<BigIntFn>(&Calculator::pow);
    const auto root = static_cast<BigIntFn>(&Calculator::root);
    const auto log = static_cast<BigIntFn>(&Calculator::log);
    const BigInt two_63("9223372036854775808");
    const BigInt two_64("18446744073709551616");
    const BigInt fact_100(
        "93326215443944152681699238856266700490715968264381621468592963895217599"
        "99322991560894146397615651828625369792082722375825118521091686400000000"
        "0000000000000000");
    const BigInt ten_30("1000000000000000000000000000000");
    const std::vector<BigIntCase> big_int_cases = {
        {.id = "add :: past int64", .fn = add, .x = two_63, .y = two_63, .expected = two_64},
        {.id = "sub :: int64 min", .fn = sub, .x = 0, .y = two_63, .expected = -two_63},
        {.id = "mul :: past int64",
         .fn = mul,
         .x = BigInt("4294967296"),
         .y = BigInt("4294967296"),
         .expected = two_64},
        {.id = "div :: a whole quotient",
         .fn = div,
         .x = fact_100,
         .y = 3,
         .expected = BigInt(
             "311087384813147175605664129520889001635719894214605404895309879650725333"
             "310766385363138213253855060954178993069424079194170617369722880000000000"
             "00000000000000")},
        {.id = "intdiv :: truncates a negative",
         .fn = intdiv,
         .x = -two_64,
         .y = 3,
         .expected = BigInt("-6148914691236517205")},
        {.id = "mod :: keeps the dividend's sign", .fn = mod, .x = -two_64, .y = 7, .expected = -2},
        {.id = "mod :: of a power",
         .fn = mod,
         .x = BigInt(
             "79684196662762430801634396610733888048770035796018348792372488521727747270"
             "3906548983154097132003"),
         .y = 7,
         .expected = 6},
        {.id = "pow :: 3^200",
         .fn = pow,
         .x = 3,
         .y = 200,
         .expected = BigInt(
             "2656139888758747693387813220357796268292334526533944959745749617390924"
             "90901302182994384699044001")},
        {.id = "pow :: one past unsigned", .fn = pow, .x = 1, .y = ten_30, .expected = 1},
        {.id = "pow :: minus one to an odd power past int64",
         .fn = pow,
         .x = -1,
         .y = BigInt("100000000000000000001"),
         .expected = -1},
        {.id = "pow :: zero past unsigned", .fn = pow, .x = 0, .y = ten_30, .expected = 0},
        {.id = "pow :: a zero power", .fn = pow, .x = two_64, .y = 0, .expected = 1},
        {.id = "pow :: at the bound",
         .fn = pow,
         .x = 2,
         .y = BigInt(kMaxIntBits),
         .expected = BigInt(1) << kMaxIntBits},
        {.id = "root :: a whole cube root",
         .fn = root,
         .x = BigInt(1) << 300,
         .y = 3,
         .expected = BigInt(1) << 100},
        {.id = "log :: base 10",
         .fn = log,
         .x = BigInt("100000000000000000000"),
         .y = 10,
         .expected = 20},
        {.id = "log :: base 3",
         .fn = log,
         .x = boost::multiprecision::pow(BigInt(3), 101),
         .y = 3,
         .expected = 101},
    };
    for (const auto &tc : big_int_cases) {
        test_detail::with_case(ctx, std::string("bigint :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, (c.*tc.fn)(tc.x, tc.y), tc.expected);
        });
    }
    using BigIntUnaryFn = BigInt (Calculator::*)(const BigInt &) const;
    struct BigIntUnaryCase {
        const char *id;
        BigIntUnaryFn fn;
        BigInt x;
        BigInt expected;
    };
    const std::vector<BigIntUnaryCase> big_int_unary_cases = {
        {.id = "sqrt :: (100!)^2",
         .fn = static_cast<BigIntUnaryFn>(&Calculator::sqrt),
         .x = fact_100 * fact_100,
         .expected = fact_100},
        {.id = "cbrt :: 2^300",
         .fn = static_cast<BigIntUnaryFn>(&Calculator::cbrt),
         .x = BigInt(1) << 300,
         .expected = BigInt(1) << 100},
        {.id = "trunc :: the integer",
         .fn = static_cast<BigIntUnaryFn>(&Calculator::trunc),
         .x = -two_64,
         .expected = -two_64},
        {.id = "floor :: the integer",
         .fn = static_cast<BigIntUnaryFn>(&Calculator::floor),
         .x = -two_64,
         .expected = -two_64},
        {.id = "ceil :: the integer",
         .fn = static_cast<BigIntUnaryFn>(&Calculator::ceil),
         .x = -two_64,
         .expected = -two_64},
        {.id = "fact :: 21",
         .fn = static_cast<BigIntUnaryFn>(&Calculator::fact),
         .x = 21,
         .expected = BigInt("51090942171709440000")},
        {.id = "gamma :: 22 is 21!",
         .fn = static_cast<BigIntUnaryFn>(&Calculator::gamma),
         .x = 22,
         .expected = BigInt("51090942171709440000")},
    };
    for (const auto &tc : big_int_unary_cases) {
        test_detail::with_case(ctx, std::string("bigint :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, (c.*tc.fn)(tc.x), tc.expected);
        });
    }
    // An upper estimate of its bits, 2 per 3, would refuse it; scripts/probe ref gives the residue.
    TEST_CASE(ctx, "bigint :: pow under the bound past a loose estimate", {
        EXPECT_EQ(ctx, BigInt(c.pow(BigInt(3), BigInt(10336)) % 1000000007), BigInt(801633402));
    });
    // A refusal is a CalculatorError, which apply's catch reads; cpp_int's own throw is not one.
    const auto refuses = [&](const auto &call) {
        EXPECT_THROWS(ctx, call());
        try {
            call();
        } catch (const CalculatorError &e) {
            EXPECT_EQ(ctx, std::string(e.what()), std::string("Math error"));
        }
    };
    // A remainder is a fraction, which the exact and BigReal retries take.
    TEST_CASE(ctx, "bigint :: div not whole refuses", {
        refuses([&] { return c.div(fact_100, BigInt(101)); });
    });
    // A zero divisor: cpp_int would throw a std::overflow_error.
    TEST_CASE(ctx, "bigint :: div by zero refuses", {
        refuses([&] { return c.div(two_64, BigInt(0)); });
    });
    TEST_CASE(ctx, "bigint :: mod by zero refuses", {
        refuses([&] { return c.mod(two_64, BigInt(0)); });
    });
    TEST_CASE(ctx, "bigint :: intdiv by zero refuses", {
        refuses([&] { return c.intdiv(two_64, BigInt(0)); });
    });
    // A negative power is a fraction, which the BigReal retry takes.
    TEST_CASE(ctx, "bigint :: pow negative exponent refuses", {
        refuses([&] { return c.pow(BigInt(2), BigInt(-64)); });
    });
    // Zero to a negative power is a pole, a Math error in every arm.
    TEST_CASE(ctx, "bigint :: pow zero to a negative refuses", {
        refuses([&] { return c.pow(BigInt(0), BigInt(-1)); });
    });
    // Past the bound from its lowest bits already: never built, BigReal takes it.
    TEST_CASE(ctx, "bigint :: pow past the bound from its lowest bits refuses", {
        refuses([&] { return c.pow(BigInt(2), BigInt(kMaxIntBits + 1)); });
    });
    // Under the bound from its lowest bits, past it once built: BigReal takes it.
    TEST_CASE(ctx, "bigint :: pow past the bound once built refuses", {
        refuses([&] { return c.pow(BigInt(10), BigInt(5000)); });
    });
    // A root or a log that is not whole is BigReal's.
    TEST_CASE(ctx, "bigint :: sqrt not whole refuses", {
        refuses([&] { return c.sqrt(BigInt(1) << 65); });
    });
    TEST_CASE(ctx, "bigint :: log not whole refuses", {
        refuses([&] { return c.log(two_64, BigInt(10)); });
    });
    // The degree narrows to long long, which exact_int_root takes.
    TEST_CASE(ctx, "bigint :: root at a degree past long long refuses", {
        refuses([&] { return c.root(two_64, ten_30); });
    });
    // BigReal gives the pole's error and the factorial past the bound.
    TEST_CASE(ctx, "bigint :: fact of a negative refuses", {
        refuses([&] { return c.fact(BigInt(-1)); });
    });
    TEST_CASE(ctx, "bigint :: fact past the bound refuses", {
        refuses([&] { return c.fact(BigInt(2000)); });
    });
    TEST_CASE(
        ctx, "bigint :: fact past int64 refuses", { refuses([&] { return c.fact(two_64); }); });

    TEST_CASE(ctx, "bigcomplex :: decimal_text negative zero normalizes to 0 (#303)", {
        const BigComplex neg_zero = BigComplex("-1e400", "0") * BigComplex(0);
        EXPECT_EQ(ctx, tcalc::decimal_text(neg_zero, 0), std::string("0"));
        EXPECT_EQ(ctx, tcalc::decimal_text(neg_zero, 20), std::string("0"));
    });
    TEST_CASE(ctx, "bigcomplex :: decimal_text NaN imaginary keeps plus sign (#303)", {
        const BigComplex re_nan_im(
            BigComplex::value_type(1), std::numeric_limits<BigComplex::value_type>::quiet_NaN());
        EXPECT_EQ(ctx, tcalc::decimal_text(re_nan_im, 20), std::string("1+nani"));
    });

    // BigComplex arithmetic
    const BigComplex bc_a("1.5", "-2.5");
    const BigComplex bc_b("0.5", "0.25");
    const BigComplex bc_div = c.div(bc_a, bc_b);
    TEST_CASE(ctx, "bigcomplex :: div roundtrip", {
        EXPECT_TRUE(ctx, approx_big(c.mul(bc_div, bc_b), bc_a));
    });

    // A power refused by the exact kernel, computed from its exact base and exponent (#231).
    // Each part within `tol` ulps of the double nearest the exact value; an exact zero part is
    // +0. The ulp is taken on got's side: below a power of two it is half the one above.
    const auto within = [](double got, double want, int tol) {
        if (want == 0.0)
            return got == 0.0 && !std::signbit(got);
        const double ulp = std::fabs(std::nextafter(want, got) - want);
        return std::fabs(got - want) <= tol * ulp;
    };
    constexpr std::int64_t kMin = (std::numeric_limits<std::int64_t>::min)();
    constexpr std::int64_t kMax = (std::numeric_limits<std::int64_t>::max)();

    struct RealPowerCase {
        const char *id;
        Rational x;
        Rational y;
        double expected;
        int tol = 1;
    };
    const std::vector<RealPowerCase> real_power_cases = {
        {.id = "a positive base",
         .x = Rational(17),
         .y = Rational(8711, 674),
         .expected = 7993386127887876.0},
        {.id = "a base that is no double",
         .x = Rational(38, 3),
         .y = Rational(20993, 82),
         .expected = 1.9724528358173784e+282},
        {.id = "a result near 1e267",
         .x = Rational(10),
         .y = Rational(331897, 1242),
         .expected = 1.6898894438436359e+267},
        {.id = "a base below one",
         .x = Rational(1, 2),
         .y = Rational(8711, 674),
         .expected = 0.00012864363123970833},
        {.id = "an odd degree past 2^53",
         .x = Rational(-2),
         .y = Rational(1, 9007199254740993),
         .expected = -1.0},
        {.id = "int64 min at an odd degree",
         .x = Rational(kMin),
         .y = Rational(1, kMax),
         .expected = -1.0},
        {.id = "a cube root past 2^53",
         .x = Rational(kMax),
         .y = Rational(1, 3),
         .expected = 2097152.0},
        {.id = "a cube root keeps the real root kernel",
         .x = Rational(109889063671LL),
         .y = Rational(1, 3),
         .expected = 4789.80858033901,
         .tol = 0},
        {.id = "a negative base at an odd degree",
         .x = Rational(-10),
         .y = Rational(1, 5),
         .expected = -1.5848931924611134},
    };
    for (const auto &tc : real_power_cases) {
        test_detail::with_case(ctx, std::string("real_power :: ") + tc.id, [&] {
            EXPECT_TRUE(ctx, within(c.real_power(tc.x, tc.y), tc.expected, tc.tol));
        });
    }

    struct PrincipalPowerCase {
        const char *id;
        Rational x;
        Rational y;
        Z expected;
    };
    const std::vector<PrincipalPowerCase> principal_power_cases = {
        {.id = "an exponent near one",
         .x = Rational(-2),
         .y = Rational(10000000000001LL, 10000000000000LL),
         .expected = Z(-2.0000000000001386, -6.283185307180022e-13)},
        {.id = "three halves on the axis",
         .x = Rational(-2),
         .y = Rational(3, 2),
         .expected = Z(0.0, -2.8284271247461903)},
        {.id = "a fraction base on the axis",
         .x = Rational(-1, 2),
         .y = Rational(3, 2),
         .expected = Z(0.0, -0.3535533905932738)},
        {.id = "a half of minus four",
         .x = Rational(-4),
         .y = Rational(1, 2),
         .expected = Z(0.0, 2.0)},
        {.id = "a large result on the axis",
         .x = Rational(-10),
         .y = Rational(301, 2),
         .expected = Z(0.0, 3.1622776601683793e+150)},
        {.id = "a large angle",
         .x = Rational(-3),
         .y = Rational(609803, 1058),
         .expected = Z(3.8745589136552445e+274, 9.2182330420805e+274)},
        {.id = "a half of int64 min",
         .x = Rational(kMin),
         .y = Rational(1, 2),
         .expected = Z(0.0, 3037000499.97605)},
    };
    for (const auto &tc : principal_power_cases) {
        test_detail::with_case(ctx, std::string("principal_power :: ") + tc.id, [&] {
            const Z got = c.principal_power(tc.x, tc.y);
            EXPECT_TRUE(ctx, within(got.real(), tc.expected.real(), 1));
            EXPECT_TRUE(ctx, within(got.imag(), tc.expected.imag(), 1));
        });
    }
}
