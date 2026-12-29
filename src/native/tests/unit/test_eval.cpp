/*
 *
 *  TCalc is a native-powered scientific desktop calculator designed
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

#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include "calc/internal/helpers.hpp"
#include "calc/pub/error_messages.hpp"
#include "eval/internal/closed_forms.hpp"
#include "eval/internal/exact.hpp"
#include "eval/internal/scalar.hpp"
#include "eval/pub/eval.hpp"
#include "eval/pub/literal.hpp"
#include "eval/pub/varstore.hpp"
#include "internal/test_helpers.hpp"
#include "internal/token_factories.hpp"
#include "value.hpp"

using tcalc::Arm;
using tcalc::arm_of;
using tcalc::CollectionKind;
using tcalc::decimal_text;
using tcalc::is_num_or_big;
using tcalc::rational_downcast;
using tcalc::to_big;
using tcalc::to_big_complex;
using tcalc::to_complex;
using tcalc::to_double;
using tcalc::to_rational;
using tcalc::Value;
using tcalc::eval::apply;
using tcalc::eval::coerce;
using tcalc::eval::eval_row;
using tcalc::eval::evaluate;
using tcalc::eval::literal_value;
using tcalc::eval::promote_complex;
using tcalc::eval::session_vars;
using tcalc::eval::VarStore;
using tcalc::ops::OpId;
namespace ops = tcalc::ops;

namespace {

/// Generic test-row template: id label, input value, expected value. Mirrors
/// test_parser.cpp's local Case so literal_value gets a row table instead of a
/// wall of TEST_CASE blocks.
template <typename InputT, typename ExpectedT> struct Case {
    const char *id;
    InputT input;
    ExpectedT expected;
};

/// Case row for literal_value: literal text -> the value it denotes.
using LitCase = Case<const char *, Value>;
/// Case row for literal_value where only the resulting arm is asserted.
using ArmCase = Case<const char *, Arm>;
/// Case row for the evaluator: source text -> the value it evaluates to.
using EvalCase = Case<const char *, Value>;
/// Case row for eval_row: a token row built by hand, where the source text has no spelling.
using RowEvalCase = Case<std::vector<tcalc::parser::Token>, Value>;
/// An apply() call: the op and its already-built operands.
struct ApplyCall {
    OpId op;
    std::vector<Value> args;
};
/// Case row for apply where the arm is the claim: the expected magnitude has no literal.
using ApplyArmCase = Case<ApplyCall, Arm>;
/// Case row for apply where the exact result is the claim; Value equality carries the arm.
using ApplyValueCase = Case<ApplyCall, Value>;
/// Case row for apply where the call itself must raise.
using ApplyRejectCase = Case<ApplyCall, std::monostate>;
/// Case row for coerce where the arm every operand lands on is the claim.
using CoerceArmCase = Case<std::vector<Value>, Arm>;
/// Operand pair and operation for the symbolic scalar table: `op` is one of * / + -.
struct ScalarOps {
    tcalc::eval::Scalar lhs;
    tcalc::eval::Scalar rhs;
    char op;
};
/// Case row for the scalar algebra: an operation on two scalars -> the scalar it must equal.
using ScalarCase = Case<ScalarOps, tcalc::eval::Scalar>;
/// Case row for a body whose value is irrational: source text -> the real it must land near.
using NearCase = Case<const char *, double>;
/// Case row for a rejected expression: source text -> nothing, it must throw.
using RejectCase = Case<const char *, std::monostate>;
/// Case rows for decimal_text, one table per overload: the value -> its display text.
using IntTextCase = Case<std::int64_t, const char *>;
using RationalTextCase = Case<Rational, const char *>;
using BigRealTextCase = Case<BigReal, const char *>;
using BigComplexTextCase = Case<BigComplex, const char *>;
using BigIntTextCase = Case<BigInt, const char *>;
using BigIntValueCase = Case<BigInt, Value>;
/// Case row for a rejected expression whose message text is part of the contract.
using MsgCase = Case<const char *, const char *>;
/// Source text paired with the angle unit to evaluate it under (EvalCase always uses the
/// default radians, so a degree/grad row needs this instead).
struct SrcUnit {
    const char *src;
    Calculator::AngleUnit unit;
};
/// Case row for the evaluator under an explicit angle unit: source text -> the value it
/// evaluates to.
using UnitEvalCase = Case<SrcUnit, Value>;
/// Case row for an evaluation under an explicit angle unit that must throw.
using UnitRejectCase = Case<SrcUnit, std::monostate>;
/// Case row for an evaluation under an explicit angle unit where only the resulting arm is
/// asserted.
using UnitArmCase = Case<SrcUnit, Arm>;
/// Case row under an explicit angle unit whose loop compares against a brute re-evaluation
/// instead of a fixed expected value, so the row itself carries none (mirrors RejectCase).
using UnitBruteCase = Case<SrcUnit, std::monostate>;
/// Case row for normalize: input tokens -> normalized tokens.
using NormCase = Case<std::vector<tcalc::parser::Token>, std::vector<tcalc::parser::Token>>;
/// Case row for shunting_yard: infix tokens -> RPN tokens.
using ShuntCase = Case<std::vector<tcalc::parser::Token>, std::vector<tcalc::parser::Token>>;

/// Which phases the exact table carries for an op.
struct RulePresence {
    bool token;
    bool value;
    bool latex = false;
};
/// Case row for the exact rule table: op id -> the phases it carries.
using RuleCase = Case<OpId, RulePresence>;
/// Case row for the table's stand-in second operand: op id -> the value, 0 when none.
using DefaultCase = Case<OpId, std::uint8_t>;

using tcalc::parser::OpToken;
using tcalc::parser::Token;
using tcalc::parser::TokenKind;
using namespace tcalc::test_tokens;

constexpr auto kRad = Calculator::AngleUnit::RAD;
constexpr auto kDeg = Calculator::AngleUnit::DEG;
constexpr auto kGrad = Calculator::AngleUnit::GRAD;

/// Evaluate a source string the way the application does: tokenize, then eval_row.
Value eval_text(const Calculator &c, const char *src, Calculator::AngleUnit u = kRad) {
    return eval_row(tcalc::parser::tokenize(src).tokens, c, u);
}

/// A literal as the evaluator reads it: the one number token tokenize gives.
Value read_literal(const char *text) {
    const auto branch = tcalc::parser::tokenize(text);
    // 1.5e tokenizes to 1.5 and e, and would read as 1.5
    if (branch.tokens.size() != 1)
        throw std::logic_error(std::string("not one number token: ") + text);
    return literal_value(std::get<tcalc::parser::NumberToken>(branch.tokens.front().data).value);
}

/// A whole row, assignment peel included: tokenize, then evaluate.
Value eval_source(const Calculator &c, const char *src, Calculator::AngleUnit u = kRad) {
    return evaluate(tcalc::parser::tokenize(src), c, u);
}

/// A real-arm Value narrowed to double, for a tolerance comparison against another arm.
double as_double(const Value &v) {
    return std::visit(
        [](const auto &x) -> double {
            if constexpr (requires { to_double(x); })
                return to_double(x);
            else
                throw std::logic_error("as_double: not a real arm");
        },
        v);
}

} // namespace

void unit_eval(TestContext &ctx) {
    TEST_CASE(ctx, "arm_of :: matches variant order", {
        EXPECT_EQ(ctx, arm_of(Value{std::int64_t{3}}), Arm::Int64);
        EXPECT_EQ(ctx, arm_of(Value{2.5}), Arm::Double);
        EXPECT_EQ(ctx, arm_of(Value{Rational(1, 2)}), Arm::Rat);
    });

    TEST_CASE(ctx, "to_rational :: int64 lifts, double never does", {
        const auto lifted = to_rational(Value{std::int64_t{5}});
        EXPECT_EQ(ctx, lifted.has_value(), true);
        EXPECT_EQ(ctx, lifted->numerator(), 5LL);
        EXPECT_EQ(ctx, to_rational(Value{2.5}).has_value(), false);
    });

    TEST_CASE(ctx, "rational_downcast :: integral -> int64, fractional -> double", {
        const Value i = rational_downcast(Value{Rational(6, 3)});
        EXPECT_EQ(ctx, arm_of(i), Arm::Int64);
        EXPECT_EQ(ctx, std::get<std::int64_t>(i), 2LL);

        const Value f = rational_downcast(Value{Rational(1, 2)});
        EXPECT_EQ(ctx, arm_of(f), Arm::Double);
        EXPECT_EQ(ctx, std::get<double>(f), 0.5);
    });

    TEST_CASE(ctx, "to_value :: unwraps a CollectionItem", {
        const Value v = tcalc::to_value(CollectionItem{2.5});
        EXPECT_EQ(ctx, arm_of(v), Arm::Double);
        EXPECT_EQ(ctx, std::get<double>(v), 2.5);
    });

    // A BigInt leaves a kernel through to_value, the one narrowing.
    const std::vector<BigIntValueCase> big_int_value_cases = {
        {.id = "fits int64 narrows",
         .input = BigInt("-9223372036854775808"),
         .expected = Value{std::numeric_limits<std::int64_t>::min()}},
        {.id = "past int64 stays",
         .input = BigInt("18446744073709551616"),
         .expected = Value{BigInt("18446744073709551616")}},
        {.id = "at the bound stays",
         .input = BigInt(1) << kMaxIntBits,
         .expected = Value{BigInt(1) << kMaxIntBits}},
        // Past the bound master's arm, from its exact digits: scripts/probe ref gives the same.
        {.id = "past the bound is a BigReal",
         .input = BigInt(1) << (kMaxIntBits + 1),
         .expected = Value{BigReal(
             "2."
             "37946299071446353017151865325601426152688937419302047494534964"
             "24665227163609e+4932")}},
    };
    for (const auto &tc : big_int_value_cases) {
        test_detail::with_case(ctx, std::string("to_value :: BigInt ") + tc.id, [&] {
            EXPECT_EQ(ctx, tcalc::to_value(tc.input), tc.expected);
            EXPECT_EQ(ctx, tcalc::to_value(CollectionItem{tc.input}), tc.expected);
        });
    }

    TEST_CASE(ctx, "to_double :: one overload per arm", {
        EXPECT_EQ(ctx, to_double(2.5), 2.5);
        EXPECT_EQ(ctx, to_double(std::int64_t{4}), 4.0);
        EXPECT_EQ(ctx, to_double(Rational(1, 4)), 0.25);
        EXPECT_EQ(ctx, to_double(BigReal("0.5")), 0.5);
    });

    TEST_CASE(ctx, "to_big :: one overload per arm", {
        EXPECT_EQ(ctx, to_big(BigReal("1.5")), BigReal("1.5"));
        EXPECT_EQ(ctx, to_big(Rational(1, 2)), BigReal("0.5"));
        // Exact: must not round-trip through double, which would give ...992.
        EXPECT_EQ(ctx, to_big(std::int64_t{9007199254740993}), BigReal("9007199254740993"));
        EXPECT_EQ(ctx, to_big(2.5), BigReal("2.5"));
        // A double widens as its shortest decimal: 1e308 is not 1.00000000000000001097e308.
        EXPECT_EQ(ctx, to_big(1e308), BigReal("1e308"));
        EXPECT_EQ(ctx, to_big(0.1), BigReal("0.1"));
        EXPECT_EQ(ctx, to_big(BigInt("-18446744073709551616")), BigReal("-18446744073709551616"));
        // The divisor of 2^{64}/0, lifted when the BigInt division refuses it.
        EXPECT_EQ(ctx, to_big(BigInt(0)), BigReal(0));
    });

    TEST_CASE(ctx, "to_complex :: one overload per arm", {
        EXPECT_EQ(ctx, to_complex(Complex(1.0, 2.0)), Complex(1.0, 2.0));
        EXPECT_EQ(ctx, to_complex(std::int64_t{3}), Complex(3.0, 0.0));
        EXPECT_EQ(ctx, to_complex(2.5), Complex(2.5, 0.0));
        EXPECT_EQ(ctx, to_complex(Rational(1, 2)), Complex(0.5, 0.0));
    });

    TEST_CASE(ctx, "to_big_complex :: one overload per arm", {
        const BigComplex bc(1.0, 2.0);
        EXPECT_EQ(ctx, to_big_complex(bc), bc);
        EXPECT_EQ(ctx, to_big_complex(Complex(1.0, 2.0)), BigComplex(1.0, 2.0));
        EXPECT_EQ(
            ctx,
            to_big_complex(Complex(0.1, 1e200)),
            BigComplex(
                tcalc::detail::BigComplexComponent("0.1"),
                tcalc::detail::BigComplexComponent("1e200")));
        EXPECT_EQ(ctx, to_big_complex(BigReal("1.5")), BigComplex(1.5, 0.0));
        EXPECT_EQ(ctx, to_big_complex(std::int64_t{3}), BigComplex(3.0, 0.0));
        EXPECT_EQ(ctx, to_big_complex(2.5), BigComplex(2.5, 0.0));
        EXPECT_EQ(ctx, to_big_complex(Rational(1, 2)), BigComplex(0.5, 0.0));
    });

    // Twenty significant digits, the result line's default.
    constexpr int kTextDigits = 20;
    using Part = tcalc::detail::BigComplexComponent;

    const std::vector<IntTextCase> int_text_cases = {
        {.id = "ten digits ending in zeros abbreviate", .input = 10000000000, .expected = "1e+10"},
        {.id = "negative abbreviates", .input = -10000000000, .expected = "-1e+10"},
        {.id = "trailing zeros drop", .input = 12345678900, .expected = "1.23456789e+10"},
        {.id = "no trailing zero stays full", .input = 12345678901, .expected = "12345678901"},
        {.id = "under 1e10 stays full", .input = 9999999999, .expected = "9999999999"},
        {.id = "int64 max stays full",
         .input = 9223372036854775807,
         .expected = "9223372036854775807"},
    };
    for (const auto &tc : int_text_cases) {
        test_detail::with_case(ctx, std::string("decimal_text :: int64 ") + tc.id, [&] {
            EXPECT_EQ(ctx, decimal_text(tc.input, kTextDigits), std::string(tc.expected));
        });
    }

    const std::vector<RationalTextCase> rational_text_cases = {
        {.id = "a third", .input = Rational(1, 3), .expected = "0.33333333333333333333"},
        {.id = "rounds the last digit",
         .input = Rational(-2, 7),
         .expected = "-0.28571428571428571429"},
        {.id = "half past 2^53 keeps its half",
         .input = Rational(9007199254740993, 2),
         .expected = "4503599627370496.5"},
        {.id = "a tenth of a millionth", .input = Rational(1, 10000000), .expected = "1e-07"},
        {.id = "past 1e10 with no trailing zero",
         .input = Rational(9223372036854775807, 3),
         .expected = "3074457345618258602.3"},
        {.id = "past 1e10 with a fraction",
         .input = Rational(1000000000005, 10),
         .expected = "100000000000.5"},
    };
    for (const auto &tc : rational_text_cases) {
        test_detail::with_case(ctx, std::string("decimal_text :: Rational ") + tc.id, [&] {
            EXPECT_EQ(ctx, decimal_text(tc.input, kTextDigits), std::string(tc.expected));
        });
    }

    const std::vector<BigRealTextCase> bigreal_text_cases = {
        {.id = "past double, twenty digits",
         .input = BigReal("1e400") / BigReal(3),
         .expected = "3.3333333333333333333e+399"},
        {.id = "2^63 exact",
         .input = BigReal("9223372036854775808"),
         .expected = "9223372036854775808"},
        {.id = "rounds up to 1e10 at twenty digits",
         .input = BigReal("9999999999.999999999999"),
         .expected = "1e+10"},
    };
    for (const auto &tc : bigreal_text_cases) {
        test_detail::with_case(ctx, std::string("decimal_text :: BigReal ") + tc.id, [&] {
            EXPECT_EQ(ctx, decimal_text(tc.input, kTextDigits), std::string(tc.expected));
        });
    }

    const std::vector<BigIntTextCase> bigint_text_cases = {
        {.id = "2^64 at twenty digits",
         .input = BigInt("18446744073709551616"),
         .expected = "18446744073709551616"},
        {.id = "1e20 abbreviates", .input = BigInt("100000000000000000000"), .expected = "1e+20"},
    };
    for (const auto &tc : bigint_text_cases) {
        test_detail::with_case(ctx, std::string("decimal_text :: BigInt ") + tc.id, [&] {
            EXPECT_EQ(ctx, decimal_text(tc.input, kTextDigits), std::string(tc.expected));
        });
    }

    // Every digit, as the literal reads it back.
    const std::vector<BigIntTextCase> integer_text_cases = {
        {.id = "trailing zeros as an exponent",
         .input = BigInt("-100000000000000000000"),
         .expected = "-1e20"},
        {.id = "no trailing zero",
         .input = BigInt("18446744073709551616"),
         .expected = "18446744073709551616"},
    };
    for (const auto &tc : integer_text_cases) {
        test_detail::with_case(ctx, std::string("integer_text :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, tcalc::integer_text(tc.input), std::string(tc.expected));
        });
    }

    const std::vector<BigComplexTextCase> bigcomplex_text_cases = {
        {.id = "imaginary alone",
         .input = BigComplex(Part(0), Part("1e400")),
         .expected = "1e+400i"},
        {.id = "negative imaginary alone",
         .input = BigComplex(Part(0), Part("-5e-201")),
         .expected = "-5e-201i"},
        {.id = "real alone", .input = BigComplex(Part("-1e800"), Part(0)), .expected = "-1e+800"},
        {.id = "zero", .input = BigComplex(Part(0), Part(0)), .expected = "0"},
        {.id = "both parts",
         .input = BigComplex(Part(1234), Part("5e200")),
         .expected = "1234+5e+200i"},
        {.id = "both parts, negative imaginary",
         .input = BigComplex(Part(1234), Part(-5)),
         .expected = "1234-5i"},
        // A unit imaginary part writes as a Complex writes it (#240).
        {.id = "imaginary one alone", .input = BigComplex(Part(0), Part(1)), .expected = "i"},
        {.id = "imaginary minus one alone",
         .input = BigComplex(Part(0), Part(-1)),
         .expected = "-i"},
        {.id = "both parts, imaginary one",
         .input = BigComplex(Part(1234), Part(1)),
         .expected = "1234+i"},
        {.id = "both parts, imaginary minus one",
         .input = BigComplex(Part(1234), Part(-1)),
         .expected = "1234-i"},
        {.id = "an imaginary part that writes as one",
         .input = BigComplex(Part(0), Part("1.000000000000000000000000000001")),
         .expected = "i"},
    };
    for (const auto &tc : bigcomplex_text_cases) {
        test_detail::with_case(ctx, std::string("decimal_text :: BigComplex ") + tc.id, [&] {
            EXPECT_EQ(ctx, decimal_text(tc.input, kTextDigits), std::string(tc.expected));
        });
    }

    TEST_CASE(ctx, "is_num_or_big :: true for int64/double/BigReal/Rational/BigInt only", {
        EXPECT_EQ(ctx, is_num_or_big(Value{std::int64_t{3}}), true);
        EXPECT_EQ(ctx, is_num_or_big(Value{2.5}), true);
        EXPECT_EQ(ctx, is_num_or_big(Value{BigReal("1.5")}), true);
        EXPECT_EQ(ctx, is_num_or_big(Value{Rational(1, 2)}), true);
        EXPECT_EQ(ctx, is_num_or_big(Value{BigInt("18446744073709551616")}), true);
        EXPECT_EQ(ctx, is_num_or_big(Value{Complex(1.0, 2.0)}), false);
        EXPECT_EQ(ctx, is_num_or_big(Value{BigComplex(1.0, 2.0)}), false);
        const tcalc::Collection coll(
            tcalc::CollectionKind::List, {CollectionItem{std::int64_t{1}}});
        EXPECT_EQ(ctx, is_num_or_big(Value{coll}), false);
    });

    TEST_CASE(ctx, "coerce :: ints lift to Rational when the op has that arm", {
        const auto out = coerce(OpId::Add, {Value{std::int64_t{2}}, Value{std::int64_t{3}}});
        EXPECT_EQ(ctx, arm_of(out[0]), Arm::Rat);
    });

    // An op with a Big arm lifts its other argument.
    TEST_CASE(ctx, "coerce :: BigReal lifts the other argument", {
        const auto out = coerce(OpId::Add, {Value{BigReal("1")}, Value{std::int64_t{2}}});
        EXPECT_EQ(ctx, arm_of(out[0]), Arm::Big);
        EXPECT_EQ(ctx, arm_of(out[1]), Arm::Big);
    });

    // An integer-only op is the one kind left with no Big arm: a BigReal past double's range
    // is rejected there before its integer rule can read it.
    TEST_CASE(ctx, "coerce :: BigReal past double into an integer-only op is an error", {
        EXPECT_THROWS(ctx, coerce(OpId::Choose, {Value{BigReal("1e400")}}));
    });
    TEST_CASE(ctx, "coerce :: BigReal in the subnormal band into an integer-only op is an error", {
        EXPECT_THROWS(ctx, coerce(OpId::Choose, {Value{BigReal("1e-310")}}));
    });
    TEST_CASE(ctx, "coerce :: BigReal below double into an integer-only op is an error", {
        EXPECT_THROWS(ctx, coerce(OpId::Choose, {Value{BigReal("1e-400")}}));
    });
    // A held BigReal goes on as a double, so an integer-only op names its integer rule.
    test_detail::with_case(ctx, "coerce :: BigReal into an integer-only op names its rule", [&] {
        const std::vector<Value> args{Value{BigReal("12157665459056928801")}, Value{Rational(2)}};
        EXPECT_THROWS(ctx, coerce(OpId::Choose, args));
        try {
            coerce(OpId::Choose, args);
        } catch (const CalculatorError &e) {
            EXPECT_EQ(ctx, std::string(e.what()), tcalc::errmsg::integers_only("choose"));
        }
    });

    // A BigReal paired with a Complex joins upward.
    TEST_CASE(ctx, "coerce :: BigReal + Complex -> BigComplex", {
        const auto out = coerce(OpId::Add, {Value{BigReal("1")}, Value{Complex(2.0, 0.0)}});
        EXPECT_EQ(ctx, arm_of(out[0]), Arm::BigCx);
        EXPECT_EQ(ctx, arm_of(out[1]), Arm::BigCx);
    });

    // A complex operand lifts the other one.
    TEST_CASE(ctx, "coerce :: a Complex argument lifts the other", {
        const auto out = coerce(OpId::Add, {Value{std::int64_t{1}}, Value{Complex(2.0, 0.0)}});
        EXPECT_EQ(ctx, arm_of(out[0]), Arm::Cx);
        EXPECT_EQ(ctx, arm_of(out[1]), Arm::Cx);
    });

    // An existing BigReal is kept, not narrowed.
    TEST_CASE(ctx, "coerce :: pow keeps an existing BigReal", {
        const auto out = coerce(OpId::Pow, {Value{BigReal("2")}, Value{std::int64_t{308}}});
        EXPECT_EQ(ctx, arm_of(out[0]), Arm::Big);
        EXPECT_EQ(ctx, arm_of(out[1]), Arm::Big);
    });

    // An op with no Rational arm downcasts, and then has to land on an arm the op really
    // has. Sinh's only real arm is Double, so the integer goes on to double rather than
    // reaching a kernel with no integer overload to take it.
    TEST_CASE(ctx, "coerce :: sinh of a rational lands on the Double arm", {
        const auto out = coerce(OpId::Sinh, {Value{Rational(5)}});
        EXPECT_EQ(ctx, arm_of(out[0]), Arm::Double);
    });

    TEST_CASE(ctx, "coerce :: permute keeps int64; non-integers are an error", {
        const auto out = coerce(OpId::Permute, {Value{std::int64_t{5}}, Value{std::int64_t{3}}});
        EXPECT_EQ(ctx, arm_of(out[0]), Arm::Int64);
        EXPECT_THROWS(ctx, coerce(OpId::Permute, {Value{1.2}, Value{4.4}}));
    });

    // An integer past 2^53 next to a Complex keeps its digits in a BigComplex (#240).
    const Value unit_i{Complex(0.0, 1.0)};
    const std::vector<CoerceArmCase> coerce_arm_cases = {
        {.id = "an Int64 past 2^53",
         .input = {Value{std::int64_t{9007199254740993}}, unit_i},
         .expected = Arm::BigCx},
        {.id = "a negative Int64 past 2^53",
         .input = {Value{std::int64_t{-9007199254740993}}, unit_i},
         .expected = Arm::BigCx},
        {.id = "a Rational integer past 2^53",
         .input = {Value{Rational(9007199254740993)}, unit_i},
         .expected = Arm::BigCx},
        {.id = "int64 min as a Rational",
         .input = {Value{Rational(std::numeric_limits<std::int64_t>::min())}, unit_i},
         .expected = Arm::BigCx},
        {.id = "2^53 itself",
         .input = {Value{std::int64_t{9007199254740992}}, unit_i},
         .expected = Arm::Cx},
        {.id = "minus 2^53",
         .input = {Value{std::int64_t{-9007199254740992}}, unit_i},
         .expected = Arm::Cx},
        {.id = "a fraction",
         .input = {Value{Rational(9007199254740993, 2)}, unit_i},
         .expected = Arm::Cx},
        {.id = "next to a double",
         .input = {Value{std::int64_t{9007199254740993}}, Value{1.0}},
         .expected = Arm::Double},
        // A BigInt keeps its arm beside a whole operand, and is a BigReal beside a fraction.
        {.id = "a BigInt beside a whole Rational",
         .input = {Value{BigInt("18446744073709551616")}, Value{Rational(3)}},
         .expected = Arm::BigInt},
        {.id = "a BigInt beside a fraction",
         .input = {Value{BigInt("18446744073709551616")}, Value{Rational(1, 3)}},
         .expected = Arm::Big},
    };
    for (const auto &tc : coerce_arm_cases) {
        test_detail::with_case(ctx, std::string("coerce :: ") + tc.id, [&] {
            for (const auto &operand : coerce(OpId::Add, tc.input)) {
                EXPECT_EQ(ctx, arm_of(operand), tc.expected);
            }
        });
    }

    TEST_CASE(ctx, "domain :: sqrt(-1) promotes, sqrt(1) does not", {
        std::vector<Value> neg{Value{std::int64_t{-1}}};
        promote_complex(OpId::Sqrt, neg);
        EXPECT_EQ(ctx, arm_of(neg[0]), Arm::Cx);

        std::vector<Value> pos{Value{std::int64_t{1}}};
        promote_complex(OpId::Sqrt, pos);
        EXPECT_EQ(ctx, arm_of(pos[0]), Arm::Int64);
    });

    TEST_CASE(ctx, "domain :: log(-1) promotes, log(1) does not", {
        std::vector<Value> neg{Value{std::int64_t{-1}}};
        promote_complex(OpId::Log, neg);
        EXPECT_EQ(ctx, arm_of(neg[0]), Arm::Cx);

        std::vector<Value> pos{Value{std::int64_t{1}}};
        promote_complex(OpId::Log, pos);
        EXPECT_EQ(ctx, arm_of(pos[0]), Arm::Int64);
    });

    TEST_CASE(ctx, "domain :: root(-1, 2) promotes; the odd degree does not", {
        std::vector<Value> even{Value{std::int64_t{-1}}, Value{std::int64_t{2}}};
        promote_complex(OpId::Root, even);
        EXPECT_EQ(ctx, arm_of(even[0]), Arm::Cx);
        EXPECT_EQ(ctx, arm_of(even[1]), Arm::Int64); // the degree is never promoted

        std::vector<Value> odd{Value{std::int64_t{-8}}, Value{std::int64_t{3}}};
        promote_complex(OpId::Root, odd);
        EXPECT_EQ(ctx, arm_of(odd[0]), Arm::Int64);
    });

    // A BigReal is read as itself, not as a double, where 1e-400 would underflow to 0 and
    // leave ln's domain.
    TEST_CASE(ctx, "domain :: sqrt of a negative BigReal promotes to BigComplex", {
        std::vector<Value> args{Value{BigReal("-1")}};
        promote_complex(OpId::Sqrt, args);
        EXPECT_EQ(ctx, arm_of(args[0]), Arm::BigCx);
    });

    TEST_CASE(ctx, "domain :: ln of a tiny positive BigReal stays real", {
        std::vector<Value> args{Value{BigReal("1e-400")}};
        promote_complex(OpId::Ln, args);
        EXPECT_EQ(ctx, arm_of(args[0]), Arm::Big);
    });

    TEST_CASE(ctx, "apply :: int + int stays exact", {
        const Calculator c;
        const Value r = apply(
            c,
            OpId::Add,
            {Value{std::int64_t{2}}, Value{std::int64_t{3}}},
            Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<Rational>(r), Rational(5));
    });

    TEST_CASE(ctx, "apply :: 1/3 stays exact", {
        const Calculator c;
        const Value r = apply(
            c,
            OpId::Div,
            {Value{std::int64_t{1}}, Value{std::int64_t{3}}},
            Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<Rational>(r), Rational(1, 3));
    });

    // A BigReal past 10^72 may be a rounded integer, and mod and trig read the digits it lost.
    test_detail::with_case(ctx, "apply :: mod of a BigReal past exact digits", [&] {
        const Calculator c;
        EXPECT_THROWS(
            ctx,
            apply(
                c,
                OpId::Mod,
                {Value{BigReal("1e72")}, Value{std::int64_t{7}}},
                Calculator::AngleUnit::RAD));
    });
    test_detail::with_case(ctx, "apply :: sin of a BigReal past exact digits", [&] {
        const Calculator c;
        EXPECT_THROWS(
            ctx, apply(c, OpId::Sin, {Value{BigReal("1e72")}}, Calculator::AngleUnit::RAD));
    });
    // coerce lifts the BigReal beside a complex: the line reads it as it arrived.
    test_detail::with_case(ctx, "apply :: sin past exact digits beside a complex", [&] {
        const Calculator c;
        std::string error;
        try {
            apply(
                c,
                OpId::Sin,
                {Value{BigReal("1e80")}, Value{Calculator::Complex(0.0, 1.0)}},
                Calculator::AngleUnit::RAD);
        } catch (const CalculatorError &e) {
            error = e.what();
        }
        EXPECT_EQ(ctx, error, std::string(tcalc::errmsg::kNeedsMultiprecision));
    });
    // coerce lifts the BigInt beside a double: the line reads its low digits as a BigReal's.
    test_detail::with_case(ctx, "apply :: mod of a BigInt past exact digits by a double", [&] {
        const Calculator c;
        std::string error;
        try {
            apply(
                c,
                OpId::Mod,
                {Value{BigInt(
                     "2037035976334486086268445688409378161051468393665936250636140449354381"
                     "299763336706183397376")},
                 Value{10.0}},
                Calculator::AngleUnit::RAD);
        } catch (const CalculatorError &e) {
            error = e.what();
        }
        EXPECT_EQ(ctx, error, std::string(tcalc::errmsg::kNeedsMultiprecision));
    });
    test_detail::with_case(ctx, "apply :: mod of a double keeps its arm past exact digits", [&] {
        const Calculator c;
        const Value r = apply(
            c, OpId::Mod, {Value{1e100}, Value{BigReal("1e400")}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, arm_of(r), Arm::Big);
    });

    TEST_CASE(ctx, "apply :: sqrt(-1) comes back Complex", {
        const Calculator c;
        const Value r = apply(c, OpId::Sqrt, {Value{std::int64_t{-1}}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<Complex>(r), Complex(0.0, 1.0));
    });

    TEST_CASE(ctx, "apply :: sqrt(4/9) stays exact", {
        const Calculator c;
        const Value r = apply(c, OpId::Sqrt, {Value{Rational(4, 9)}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<Rational>(r), Rational(2, 3));
    });

    TEST_CASE(ctx, "apply :: sqrt(-1/1) leaves the exact arm, then the real domain", {
        const Calculator c;
        const Value r = apply(c, OpId::Sqrt, {Value{Rational(-1)}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<Complex>(r), Complex(0.0, 1.0));
    });

    TEST_CASE(ctx, "apply :: sqrt(-1/4) promotes the downcast double", {
        const Calculator c;
        const Value r = apply(c, OpId::Sqrt, {Value{Rational(-1, 4)}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<Complex>(r), Complex(0.0, 0.5));
    });

    TEST_CASE(ctx, "apply :: sqrt(2) is not exact, so it falls back to double", {
        const Calculator c;
        const Value r = apply(c, OpId::Sqrt, {Value{Rational(2)}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, arm_of(r), Arm::Double);
        EXPECT_TRUE(ctx, approx(std::get<double>(r), 1.4142135623730951));
    });

    TEST_CASE(ctx, "apply :: pow(10, 400) comes back BigInt", {
        const Calculator c;
        const Value r = apply(
            c,
            OpId::Pow,
            {Value{std::int64_t{10}}, Value{std::int64_t{400}}},
            Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, arm_of(r), Arm::BigInt);
    });

    TEST_CASE(ctx, "apply :: sqr of a rational stays exact", {
        const Calculator c;
        const Value r = apply(c, OpId::Sqr, {Value{Rational(1, 2)}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<Rational>(r), Rational(1, 4));
    });

    TEST_CASE(ctx, "apply :: fact of a rational is an exact integer", {
        const Calculator c;
        const Value r = apply(c, OpId::Fact, {Value{Rational(5)}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<std::int64_t>(r), std::int64_t{120});
    });

    TEST_CASE(ctx, "apply :: sin honours the angle unit", {
        const Calculator c;
        const Value r = apply(c, OpId::Sin, {Value{std::int64_t{90}}}, Calculator::AngleUnit::DEG);
        EXPECT_EQ(ctx, std::get<double>(r), 1.0);
    });

    TEST_CASE(ctx, "apply :: permute of non-integers reports rather than truncating", {
        const Calculator c;
        EXPECT_THROWS(
            ctx, apply(c, OpId::Permute, {Value{1.2}, Value{4.4}}, Calculator::AngleUnit::RAD));
    });

    TEST_CASE(ctx, "apply :: fact of a complex is an error", {
        const Calculator c;
        EXPECT_THROWS(
            ctx, apply(c, OpId::Fact, {Value{Complex(1.0, 2.0)}}, Calculator::AngleUnit::RAD));
    });

    // Required fix #1's own regression tests: mixed int64/double must homogenise to
    // double so dispatch's same-arm requirement does not throw on ordinary arithmetic.
    TEST_CASE(ctx, "apply :: int64 + double homogenises instead of throwing", {
        const Calculator c;
        const Value r =
            apply(c, OpId::Add, {Value{std::int64_t{2}}, Value{3.5}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<double>(r), 5.5);
    });

    TEST_CASE(ctx, "apply :: int64 * double homogenises instead of throwing", {
        const Calculator c;
        const Value r =
            apply(c, OpId::Mul, {Value{std::int64_t{2}}, Value{0.5}}, Calculator::AngleUnit::RAD);
        EXPECT_EQ(ctx, std::get<double>(r), 1.0);
    });

    // Range promotion: one rule, after dispatch, for every op. IEEE-754 makes inf, a
    // spurious zero and a subnormal exact detectors, so no magnitude estimate is needed.
    // Every row below returned a collapsed or overflowed double before the rule existed.
    constexpr std::int64_t kI64Max = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t kI64Min = std::numeric_limits<std::int64_t>::min();
    const std::vector<ApplyArmCase> range_promotion_arm_cases = {
        // An exact kernel that overflows int64 retries in BigInt, which holds the integer.
        {.id = "pow(3, 40) overflows the exact arm into BigInt",
         .input = {OpId::Pow, {Value{Rational(3)}, Value{Rational(40)}}},
         .expected = Arm::BigInt},
        {.id = "pow(1/3, 40) overflows the exact denominator into BigReal",
         .input = {OpId::Pow, {Value{Rational(1, 3)}, Value{Rational(40)}}},
         .expected = Arm::Big},
        {.id = "add(int64 max, 2) overflows the exact arm into BigInt",
         .input = {OpId::Add, {Value{Rational(kI64Max)}, Value{Rational(2)}}},
         .expected = Arm::BigInt},
        {.id = "mul(3037000500, 3037000500) overflows the exact arm into BigInt",
         .input = {OpId::Mul, {Value{Rational(3037000500)}, Value{Rational(3037000500)}}},
         .expected = Arm::BigInt},
        {.id = "div(int64 max, 1/2) overflows the exact arm into BigReal",
         .input = {OpId::Div, {Value{Rational(kI64Max)}, Value{Rational(1, 2)}}},
         .expected = Arm::Big},
        // intdiv of integers runs exact; doubles widen once a double could not hold an
        // operand or the quotient, and a quotient past int64 overflows the exact arm.
        {.id = "intdiv(int64 max, 1) stays an integer",
         .input = {OpId::IntDiv, {Value{kI64Max}, Value{std::int64_t{1}}}},
         .expected = Arm::Int64},
        {.id = "intdiv(2^53+1, 1) stays an integer",
         .input = {OpId::IntDiv, {Value{std::int64_t{9007199254740993}}, Value{std::int64_t{1}}}},
         .expected = Arm::Int64},
        {.id = "intdiv(1e18, 1e18) stays an integer",
         .input =
             {OpId::IntDiv,
              {Value{Rational(1000000000000000000)}, Value{Rational(1000000000000000000)}}},
         .expected = Arm::Int64},
        {.id = "intdiv(int64 min, -1) overflows the exact arm into BigInt",
         .input =
             {OpId::IntDiv,
              {Value{Rational(std::numeric_limits<std::int64_t>::min())}, Value{Rational(-1)}}},
         .expected = Arm::BigInt},
        {.id = "intdiv(1e19, 3) widens into BigReal",
         .input = {OpId::IntDiv, {Value{1e19}, Value{3.0}}},
         .expected = Arm::Big},
        // The ops built on pow and sub overflow the same exact kernel.
        {.id = "sqr(3037000500) overflows the exact arm into BigInt",
         .input = {OpId::Sqr, {Value{Rational(3037000500)}}},
         .expected = Arm::BigInt},
        {.id = "cube(3486784401) overflows the exact arm into BigInt",
         .input = {OpId::Cube, {Value{Rational(3486784401)}}},
         .expected = Arm::BigInt},
        {.id = "pow10(23) overflows the exact arm into BigInt",
         .input = {OpId::Pow10, {Value{Rational(23)}}},
         .expected = Arm::BigInt},
        {.id = "percent(1/922337203685477580) overflows the exact denominator into BigReal",
         .input = {OpId::Percent, {Value{Rational(1, 922337203685477580)}}},
         .expected = Arm::Big},
        {.id = "negate(int64 min) overflows the exact arm into BigInt",
         .input = {OpId::Negate, {Value{Rational(std::numeric_limits<std::int64_t>::min())}}},
         .expected = Arm::BigInt},
        {.id = "pow(1e-200, 3) underflows into BigReal",
         .input = {OpId::Pow, {Value{1e-200}, Value{3.0}}},
         .expected = Arm::Big},
        {.id = "mul(1e200, 1e200) overflows into BigReal",
         .input = {OpId::Mul, {Value{1e200}, Value{1e200}}},
         .expected = Arm::Big},
        {.id = "mul(1e-200, 1e-200) underflows into BigReal",
         .input = {OpId::Mul, {Value{1e-200}, Value{1e-200}}},
         .expected = Arm::Big},
        {.id = "pow(2, -1075) underflows into BigReal",
         .input = {OpId::Pow, {Value{2.0}, Value{-1075.0}}},
         .expected = Arm::Big},
        // The band below 1e-308, where a double is subnormal and has already lost digits.
        {.id = "pow(2, -1030) goes subnormal into BigReal",
         .input = {OpId::Pow, {Value{2.0}, Value{-1030.0}}},
         .expected = Arm::Big},
        {.id = "mul(1e200i, 1e200i) overflows into BigComplex",
         .input = {OpId::Mul, {Value{Complex(0.0, 1e200)}, Value{Complex(0.0, 1e200)}}},
         .expected = Arm::BigCx},
        {.id = "add(1e308i, 1e308i) overflows into BigComplex",
         .input = {OpId::Add, {Value{Complex(0.0, 1e308)}, Value{Complex(0.0, 1e308)}}},
         .expected = Arm::BigCx},
        {.id = "mul(1e-200i, 1e-200i) underflows into BigComplex",
         .input = {OpId::Mul, {Value{Complex(0.0, 1e-200)}, Value{Complex(0.0, 1e-200)}}},
         .expected = Arm::BigCx},
        {.id = "mul(1e-160i, 1e-160i) goes subnormal into BigComplex",
         .input = {OpId::Mul, {Value{Complex(0.0, 1e-160)}, Value{Complex(0.0, 1e-160)}}},
         .expected = Arm::BigCx},
        {.id = "mul of 1e300+1e300i by itself overflows into BigComplex",
         .input = {OpId::Mul, {Value{Complex(1e300, 1e300)}, Value{Complex(1e300, 1e300)}}},
         .expected = Arm::BigCx},
        {.id = "pow(2i, 2000) overflows into BigComplex",
         .input = {OpId::Pow, {Value{Complex(0.0, 2.0)}, Value{Complex(2000.0, 0.0)}}},
         .expected = Arm::BigCx},
        {.id = "exp(1000+i) overflows into BigComplex",
         .input = {OpId::Exp, {Value{Complex(1000.0, 1.0)}}},
         .expected = Arm::BigCx},
        {.id = "sinh(1000+i) overflows into BigComplex",
         .input = {OpId::Sinh, {Value{Complex(1000.0, 1.0)}}},
         .expected = Arm::BigCx},
        {.id = "cosh(1000) overflows into BigReal",
         .input = {OpId::Cosh, {Value{1000.0}}},
         .expected = Arm::Big},
        // An op with a BigReal arm runs it on a BigReal, whether a double holds it or not.
        {.id = "atan(3^40 in BigReal) runs the BigReal arm",
         .input = {OpId::Atan, {Value{BigReal("12157665459056928801")}}},
         .expected = Arm::Big},
        {.id = "asin(3^-40 in BigReal) runs the BigReal arm",
         .input = {OpId::Asin, {Value{BigReal(1) / BigReal("12157665459056928801")}}},
         .expected = Arm::Big},
        {.id = "cbrt(3^42 in BigReal) runs the BigReal arm",
         .input = {OpId::Cbrt, {Value{BigReal("109418989131512359209")}}},
         .expected = Arm::Big},
        {.id = "atan(1e400 in BigReal) runs the BigReal arm",
         .input = {OpId::Atan, {Value{BigReal("1e400")}}},
         .expected = Arm::Big},
        // #301: a negative BigReal base promotes the pair to BigComplex, not a Math error.
        {.id = "log(5, -1e400 in BigReal) runs the BigComplex arm",
         .input = {OpId::Log, {Value{std::int64_t{5}}, Value{BigReal("-1e400")}}},
         .expected = Arm::BigCx},
        {.id = "add(2^64 in BigInt, i) runs the BigComplex arm",
         .input = {OpId::Add, {Value{BigInt("18446744073709551616")}, Value{Complex(0.0, 1.0)}}},
         .expected = Arm::BigCx},
        // Not whole, or past the bound: the BigInt kernel refuses and BigReal takes it, as on
        // master.
        {.id = "sqrt(2^65 in BigInt) runs the BigReal arm",
         .input = {OpId::Sqrt, {Value{BigInt(1) << 65}}},
         .expected = Arm::Big},
        {.id = "log(2^64 in BigInt, 10) runs the BigReal arm",
         .input = {OpId::Log, {Value{BigInt("18446744073709551616")}, Value{std::int64_t{10}}}},
         .expected = Arm::Big},
        {.id = "fact(2000) past the bound runs the BigReal arm",
         .input = {OpId::Fact, {Value{Rational(2000)}}},
         .expected = Arm::Big},
        {.id = "choose(10^18, 5*10^17) past the bound runs the BigReal arm",
         .input =
             {OpId::Choose,
              {Value{std::int64_t{1000000000000000000}}, Value{std::int64_t{500000000000000000}}}},
         .expected = Arm::Big},
        // A double holds 5: sin keeps master's double.
        {.id = "sin(5) stays a double",
         .input = {OpId::Sin, {Value{std::int64_t{5}}}},
         .expected = Arm::Double},
    };

    for (const auto &tc : range_promotion_arm_cases) {
        test_detail::with_case(ctx, std::string("apply :: ") + tc.id, [&] {
            const Calculator c;
            const Value r = apply(c, tc.input.op, tc.input.args, Calculator::AngleUnit::RAD);
            EXPECT_EQ(ctx, arm_of(r), tc.expected);
        });
    }

    // The other side of the rule: a zero it cannot mistake for an underflow keeps its double.
    const std::vector<ApplyValueCase> range_promotion_value_cases = {
        {.id = "mul(0, 5) keeps a zero operand's zero",
         .input = {OpId::Mul, {Value{0.0}, Value{5.0}}},
         .expected = Value{0.0}},
        {.id = "mod(93, 3) keeps an exact division's zero",
         .input = {OpId::Mod, {Value{93.0}, Value{3.0}}},
         .expected = Value{0.0}},
        {.id = "sub(5, 5) keeps a difference's zero",
         .input = {OpId::Sub, {Value{5.0}, Value{5.0}}},
         .expected = Value{0.0}},
        // An exact kernel whose answer is rational but past int64 retries in BigReal.
        {.id = "pow(2, 64) overflows the exact arm into BigInt",
         .input = {OpId::Pow, {Value{Rational(2)}, Value{Rational(64)}}},
         .expected = Value{BigInt("18446744073709551616")}},
        {.id = "add(int64 max, 1) overflows the exact arm into BigInt",
         .input = {OpId::Add, {Value{kI64Max}, Value{std::int64_t{1}}}},
         .expected = Value{BigInt("9223372036854775808")}},
        {.id = "mul(int64 max, 2) overflows the exact arm into BigInt",
         .input = {OpId::Mul, {Value{Rational(kI64Max)}, Value{Rational(2)}}},
         .expected = Value{BigInt("18446744073709551614")}},
        // 2^62 fits int64, but the overflow estimate bounds the power with a margin.
        {.id = "pow(2, 62) at the estimate's bound is an int64",
         .input = {OpId::Pow, {Value{Rational(2)}, Value{Rational(62)}}},
         .expected = Value{std::int64_t{4611686018427387904}}},
        {.id = "pow10(19) overflows the exact arm into BigInt",
         .input = {OpId::Pow10, {Value{Rational(19)}}},
         .expected = Value{BigInt("10000000000000000000")}},
        {.id = "sqr(2^32) overflows the exact arm into BigInt",
         .input = {OpId::Sqr, {Value{Rational(4294967296)}}},
         .expected = Value{BigInt("18446744073709551616")}},
        // Past the bound, the exact product's leading digits (to_value).
        {.id = "mul(2^16384 in BigInt, 2) past the bound is a BigReal",
         .input = {OpId::Mul, {Value{BigInt(1) << kMaxIntBits}, Value{BigInt(2)}}},
         .expected = Value{BigReal(
             "2.3794629907144635301715186532560142615268893741930204749453496424665227163609e+"
             "4932")}},
        {.id = "div(100! in BigInt, 3) is a whole BigInt",
         .input =
             {OpId::Div,
              {Value{BigInt(
                   "9332621544394415268169923885626670049071596826438162146859296389521759"
                   "9993229915608941463976156518286253697920827223758251185210916864000000"
                   "000000000000000000")},
               Value{Rational(3)}}},
         .expected = Value{BigInt(
             "3110873848131471756056641295208890016357198942146054048953098796507253"
             "3331076638536313821325385506095417899306942407919417061736972288000000"
             "000000000000000000")}},
        // A remainder: the BigReal master gives for 100!/101 in BigReal.
        {.id = "div(100! in BigInt, 101) is a BigReal",
         .input =
             {OpId::Div,
              {Value{BigInt(
                   "9332621544394415268169923885626670049071596826438162146859296389521759"
                   "9993229915608941463976156518286253697920827223758251185210916864000000"
                   "000000000000000000")},
               Value{Rational(101)}}},
         .expected = Value{BigReal(
             "9.240219350885559671455370183788782226803561214295210046395342959922534652795e+"
             "155")}},
        {.id = "percent(10^22 in BigInt) is a BigInt",
         .input = {OpId::Percent, {Value{BigInt("10000000000000000000000")}}},
         .expected = Value{BigInt("100000000000000000000")}},
        {.id = "recip(2^64 in BigInt) is a BigReal",
         .input = {OpId::Recip, {Value{BigInt("18446744073709551616")}}},
         .expected = Value{BigReal("5.42101086242752217003726400434970855712890625e-20")}},
        {.id = "negate(2^63 in BigInt) is int64 min",
         .input = {OpId::Negate, {Value{BigInt("9223372036854775808")}}},
         .expected = Value{kI64Min}},
        // Beside a double, a BigInt is the whole BigReal master holds.
        {.id = "mod(32 in BigInt, 10.0) is master's BigReal",
         .input = {OpId::Mod, {Value{BigInt(32)}, Value{10.0}}},
         .expected = Value{BigReal(2)}},
        {.id = "add(2^64 in BigInt, 0.1) is master's BigReal",
         .input = {OpId::Add, {Value{BigInt("18446744073709551616")}, Value{0.1}}},
         .expected = Value{BigReal("18446744073709551616.1")}},
        // The BigInt retry refuses these, and BigReal answers as on master.
        {.id = "pow(2, -64) is master's BigReal",
         .input = {OpId::Pow, {Value{Rational(2)}, Value{Rational(-64)}}},
         .expected = Value{BigReal("5.42101086242752217003726400434970855712890625e-20")}},
        {.id = "pow(10, 5000) is master's BigReal",
         .input = {OpId::Pow, {Value{Rational(10)}, Value{Rational(5000)}}},
         .expected = Value{BigReal("1e5000")}},
        {.id = "pow(3, 40) is exact in BigInt",
         .input = {OpId::Pow, {Value{Rational(3)}, Value{Rational(40)}}},
         .expected = Value{BigInt("12157665459056928801")}},
        // A whole root under a power past int64 raises in BigInt (#263).
        {.id = "pow(27, 41/3) is exact in BigInt",
         .input = {OpId::Pow, {Value{Rational(27)}, Value{Rational(41, 3)}}},
         .expected = Value{BigInt("36472996377170786403")}},
        {.id = "pow(8, 70/3) is exact in BigInt",
         .input = {OpId::Pow, {Value{Rational(8)}, Value{Rational(70, 3)}}},
         .expected = Value{BigInt("1180591620717411303424")}},
        {.id = "pow(4, 65/2) is exact in BigInt",
         .input = {OpId::Pow, {Value{Rational(4)}, Value{Rational(65, 2)}}},
         .expected = Value{BigInt("36893488147419103232")}},
        {.id = "pow(1/4, -65/2) is exact in BigReal",
         .input = {OpId::Pow, {Value{Rational(1, 4)}, Value{Rational(-65, 2)}}},
         .expected = Value{BigReal("36893488147419103232")}},
        {.id = "pow(1/8, 70/3) is exact in BigReal",
         .input = {OpId::Pow, {Value{Rational(1, 8)}, Value{Rational(70, 3)}}},
         .expected = Value{BigReal("8.470329472543003390683225006796419620513916015625e-22")}},
        {.id = "root(27, 3/41) is exact in BigInt",
         .input = {OpId::Root, {Value{Rational(27)}, Value{Rational(3, 41)}}},
         .expected = Value{BigInt("36472996377170786403")}},
        {.id = "root(4, 2/65) is exact in BigInt",
         .input = {OpId::Root, {Value{Rational(4)}, Value{Rational(2, 65)}}},
         .expected = Value{BigInt("36893488147419103232")}},
        {.id = "pow(3^39, 4/3) roots a base past 2^53 exactly",
         .input = {OpId::Pow, {Value{Rational(4052555153018976267)}, Value{Rational(4, 3)}}},
         .expected = Value{BigInt("6461081889226673298932241")}},
        {.id = "root(3037000500, 1/2) is its square, exact in BigInt",
         .input = {OpId::Root, {Value{Rational(3037000500)}, Value{Rational(1, 2)}}},
         .expected = Value{BigInt("9223372037000250000")}},
        {.id = "root(1/8, 3/70) is exact in BigReal",
         .input = {OpId::Root, {Value{Rational(1, 8)}, Value{Rational(3, 70)}}},
         .expected = Value{BigReal("8.470329472543003390683225006796419620513916015625e-22")}},
        // 2^62 fits int64, but the overflow estimate bounds the power with a margin, as 2^{62} is;
        // the BigInt retry narrows it back.
        {.id = "pow(8, 62/3) at the estimate's bound is an int64",
         .input = {OpId::Pow, {Value{Rational(8)}, Value{Rational(62, 3)}}},
         .expected = Value{std::int64_t{4611686018427387904}}},
        {.id = "pow(8, 61/3) under the bound stays exact",
         .input = {OpId::Pow, {Value{Rational(8)}, Value{Rational(61, 3)}}},
         .expected = Value{Rational(2305843009213693952)}},
        {.id = "pow(-27, 41/3) roots first as before",
         .input = {OpId::Pow, {Value{Rational(-27)}, Value{Rational(41, 3)}}},
         .expected = Value{BigInt("-36472996377170786403")}},
        {.id = "pow(1000, 7/3) inside int64 stays exact",
         .input = {OpId::Pow, {Value{Rational(1000)}, Value{Rational(7, 3)}}},
         .expected = Value{Rational(10000000)}},
        // An irrational root keeps the corrected double power, correctly rounded here.
        {.id = "pow(2, 70/3) with an irrational root stays a double",
         .input = {OpId::Pow, {Value{Rational(2)}, Value{Rational(70, 3)}}},
         .expected = Value{10568983.798516532}},
        {.id = "mul(int64 max, int64 max) is exact in BigInt",
         .input = {OpId::Mul, {Value{Rational(kI64Max)}, Value{Rational(kI64Max)}}},
         .expected = Value{BigInt("85070591730234615847396907784232501249")}},
        {.id = "intdiv(int64 max, 2^40) is an exact integer",
         .input = {OpId::IntDiv, {Value{kI64Max}, Value{std::int64_t{1099511627776}}}},
         .expected = Value{std::int64_t{8388607}}},
        {.id = "intdiv(-int64 max, 2) truncates to an exact integer",
         .input = {OpId::IntDiv, {Value{-kI64Max}, Value{std::int64_t{2}}}},
         .expected = Value{std::int64_t{-4611686018427387903}}},
        {.id = "intdiv(2^62, 3) is an exact integer",
         .input = {OpId::IntDiv, {Value{Rational(4611686018427387904)}, Value{Rational(3)}}},
         .expected = Value{std::int64_t{1537228672809129301}}},
        {.id = "intdiv(-int64 max, -1) is an exact integer",
         .input = {OpId::IntDiv, {Value{Rational(-kI64Max)}, Value{Rational(-1)}}},
         .expected = Value{kI64Max}},
        {.id = "intdiv(7/2, 1/3) truncates a fraction's quotient",
         .input = {OpId::IntDiv, {Value{Rational(7, 2)}, Value{Rational(1, 3)}}},
         .expected = Value{std::int64_t{10}}},
        {.id = "intdiv(-7, 2) truncates toward zero",
         .input = {OpId::IntDiv, {Value{Rational(-7)}, Value{Rational(2)}}},
         .expected = Value{std::int64_t{-3}}},
        {.id = "intdiv(int64 min, -1) is exact in BigInt",
         .input =
             {OpId::IntDiv,
              {Value{Rational(std::numeric_limits<std::int64_t>::min())}, Value{Rational(-1)}}},
         .expected = Value{BigInt("9223372036854775808")}},
        // The reciprocal of int64 min does not fit int64 (#249): the retry gives the exact
        // decimal value in BigReal (#303). A root near 1 is 1 in double; the digits past it are
        // #231.
        // Negating the exponent int64 min froze a Release build's squaring loop.
        {.id = "pow(1, int64 min) is 1",
         .input = {OpId::Pow, {Value{Rational(1)}, Value{Rational(kI64Min)}}},
         .expected = Value{Rational(1)}},
        {.id = "pow(-1, int64 min) is 1",
         .input = {OpId::Pow, {Value{Rational(-1)}, Value{Rational(kI64Min)}}},
         .expected = Value{Rational(1)}},
        {.id = "pow(-1, -int64 max) is -1",
         .input = {OpId::Pow, {Value{Rational(-1)}, Value{Rational(-kI64Max)}}},
         .expected = Value{Rational(-1)}},
        {.id = "pow(int64 min, -1) is exact in BigReal",
         .input = {OpId::Pow, {Value{Rational(kI64Min)}, Value{Rational(-1)}}},
         .expected = Value{BigReal("-1.08420217248550443400745280086994171142578125e-19")}},
        // The root of int64 min fits before its reciprocal is taken.
        {.id = "pow(int64 min, -1/3) is exact",
         .input = {OpId::Pow, {Value{Rational(kI64Min)}, Value{Rational(-1, 3)}}},
         .expected = Value{Rational(-1, 2097152)}},
        {.id = "root(int64 min, -3) is exact",
         .input = {OpId::Root, {Value{Rational(kI64Min)}, Value{Rational(-3)}}},
         .expected = Value{Rational(-1, 2097152)}},
        {.id = "recip(int64 min) is exact in double",
         .input = {OpId::Recip, {Value{Rational(kI64Min)}}},
         .expected = Value{-1.0842021724855044e-19}},
        {.id = "recip(int64 min / 3) is exact in double",
         .input = {OpId::Recip, {Value{Rational(kI64Min, 3)}}},
         .expected = Value{-3.2526065174565133e-19}},
        {.id = "root(int64 min, -1) is exact in double",
         .input = {OpId::Root, {Value{Rational(kI64Min)}, Value{Rational(-1)}}},
         .expected = Value{-1.0842021724855044e-19}},
        {.id = "root(1, int64 min) is 1",
         .input = {OpId::Root, {Value{Rational(1)}, Value{Rational(kI64Min)}}},
         .expected = Value{1.0}},
        {.id = "root(1/2, int64 min) is 1 in double",
         .input = {OpId::Root, {Value{Rational(1, 2)}, Value{Rational(kI64Min)}}},
         .expected = Value{1.0}},
        {.id = "root(1/3, int64 min) is 1 in double",
         .input = {OpId::Root, {Value{Rational(1, 3)}, Value{Rational(kI64Min)}}},
         .expected = Value{1.0}},
        {.id = "root(int64 max, int64 min) is 1 in double",
         .input = {OpId::Root, {Value{Rational(kI64Max)}, Value{Rational(kI64Min)}}},
         .expected = Value{1.0}},
        {.id = "root(8, int64 min / 3) is 1 in double",
         .input = {OpId::Root, {Value{Rational(8)}, Value{Rational(kI64Min, 3)}}},
         .expected = Value{1.0}},
        {.id = "fact(18) is an exact integer",
         .input = {OpId::Fact, {Value{std::int64_t{18}}}},
         .expected = Value{std::int64_t{6402373705728000}}},
        {.id = "fact(21) is exact in BigInt",
         .input = {OpId::Fact, {Value{std::int64_t{21}}}},
         .expected = Value{BigInt("51090942171709440000")}},
        {.id = "fact(25) is exact in BigInt",
         .input = {OpId::Fact, {Value{std::int64_t{25}}}},
         .expected = Value{BigInt("15511210043330985984000000")}},
        {.id = "gamma(19) is an exact integer",
         .input = {OpId::Gamma, {Value{std::int64_t{19}}}},
         .expected = Value{std::int64_t{6402373705728000}}},
        {.id = "gamma(26) is exact in BigInt",
         .input = {OpId::Gamma, {Value{std::int64_t{26}}}},
         .expected = Value{BigInt("15511210043330985984000000")}},
        {.id = "fact(100) is exact in BigInt",
         .input = {OpId::Fact, {Value{Rational(100)}}},
         .expected = Value{BigInt(
             "9332621544394415268169923885626670049071596826438162146859296389521759"
             "9993229915608941463976156518286253697920827223758251185210916864000000"
             "000000000000000000")}},
        {.id = "choose(100, 50) is exact in BigInt",
         .input = {OpId::Choose, {Value{std::int64_t{100}}, Value{std::int64_t{50}}}},
         .expected = Value{BigInt("100891344545564193334812497256")}},
        {.id = "permute(10, 3) is an int64",
         .input = {OpId::Permute, {Value{std::int64_t{10}}, Value{std::int64_t{3}}}},
         .expected = Value{std::int64_t{720}}},
        {.id = "sqrt(2^64 in BigInt) is the int64 root",
         .input = {OpId::Sqrt, {Value{BigInt("18446744073709551616")}}},
         .expected = Value{std::int64_t{4294967296}}},
        {.id = "sqrt((100!)^2 in BigInt) is 100!",
         .input =
             {OpId::Sqrt,
              {Value{
                  BigInt(
                      "9332621544394415268169923885626670049071596826438162146859296389521759"
                      "9993229915608941463976156518286253697920827223758251185210916864000000"
                      "000000000000000000") *
                  BigInt(
                      "9332621544394415268169923885626670049071596826438162146859296389521759"
                      "9993229915608941463976156518286253697920827223758251185210916864000000"
                      "000000000000000000")}}},
         .expected = Value{BigInt(
             "9332621544394415268169923885626670049071596826438162146859296389521759"
             "9993229915608941463976156518286253697920827223758251185210916864000000"
             "000000000000000000")}},
        {.id = "root(2^300 in BigInt, 3) is 2^100",
         .input = {OpId::Root, {Value{BigInt(1) << 300}, Value{std::int64_t{3}}}},
         .expected = Value{BigInt(1) << 100}},
        {.id = "log(10^20 in BigInt, 10) is the int64 20",
         .input = {OpId::Log, {Value{BigInt("100000000000000000000")}, Value{std::int64_t{10}}}},
         .expected = Value{std::int64_t{20}}},
        {.id = "log(3^101 in BigInt, 3) is the int64 101",
         .input =
             {OpId::Log,
              {Value{boost::multiprecision::pow(BigInt(3), 101)}, Value{std::int64_t{3}}}},
         .expected = Value{std::int64_t{101}}},
        {.id = "floor(10^20 in BigInt) is the BigInt",
         .input = {OpId::Floor, {Value{BigInt("100000000000000000000")}}},
         .expected = Value{BigInt("100000000000000000000")}},
        {.id = "floor(5) stays a double",
         .input = {OpId::Floor, {Value{std::int64_t{5}}}},
         .expected = Value{5.0}},
        {.id = "trunc(2^62+1) keeps its digits",
         .input = {OpId::Trunc, {Value{std::int64_t{4611686018427387905}}}},
         .expected = Value{std::int64_t{4611686018427387905}}},
        {.id = "intdiv(int64 max, 1/2) is exact in BigReal",
         .input = {OpId::IntDiv, {Value{Rational(kI64Max)}, Value{Rational(1, 2)}}},
         .expected = Value{BigReal("18446744073709551614")}},
        {.id = "sqr(3037000500) is exact in BigInt",
         .input = {OpId::Sqr, {Value{Rational(3037000500)}}},
         .expected = Value{BigInt("9223372037000250000")}},
        // The square fits int64, but rational_pow_overflows bounds the squaring loop by a log2
        // estimate with a 62-bit margin, so it retries in BigInt, which narrows it back.
        {.id = "sqr(3037000499) is an int64",
         .input = {OpId::Sqr, {Value{Rational(3037000499)}}},
         .expected = Value{std::int64_t{9223372030926249001}}},
        {.id = "cube(3486784401) is exact in BigInt",
         .input = {OpId::Cube, {Value{Rational(3486784401)}}},
         .expected = Value{BigInt("42391158275216203514294433201")}},
        {.id = "pow10(23) is exact in BigInt",
         .input = {OpId::Pow10, {Value{Rational(23)}}},
         .expected = Value{BigInt("100000000000000000000000")}},
        {.id = "pow10(-23) is exact in BigReal",
         .input = {OpId::Pow10, {Value{Rational(-23)}}},
         .expected = Value{BigReal("1e-23")}},
        {.id = "negate(int64 min) is exact in BigInt",
         .input = {OpId::Negate, {Value{Rational(std::numeric_limits<std::int64_t>::min())}}},
         .expected = Value{BigInt("9223372036854775808")}},
        {.id = "intdiv(7, 2) stays an integer",
         .input = {OpId::IntDiv, {Value{std::int64_t{7}}, Value{std::int64_t{2}}}},
         .expected = Value{std::int64_t{3}}},
        {.id = "intdiv(2^53-1, 1) stays an integer",
         .input = {OpId::IntDiv, {Value{std::int64_t{9007199254740991}}, Value{std::int64_t{1}}}},
         .expected = Value{std::int64_t{9007199254740991}}},
        {.id = "root(2, 2) is irrational, so it falls back to double",
         .input = {OpId::Root, {Value{Rational(2)}, Value{Rational(2)}}},
         .expected = Value{std::numbers::sqrt2}},
        {.id = "mul(i, i) keeps a zero part",
         .input = {OpId::Mul, {Value{Complex(0.0, 1.0)}, Value{Complex(0.0, 1.0)}}},
         .expected = Value{Complex(-1.0, 0.0)}},
        {.id = "sub(1+i, 1+i) keeps a difference's zero",
         .input = {OpId::Sub, {Value{Complex(1.0, 1.0)}, Value{Complex(1.0, 1.0)}}},
         .expected = Value{Complex(0.0, 0.0)}},
        {.id = "mul(0, 5) keeps a complex zero operand's zero",
         .input = {OpId::Mul, {Value{Complex(0.0, 0.0)}, Value{Complex(5.0, 0.0)}}},
         .expected = Value{Complex(0.0, 0.0)}},
        {.id = "add(1.5e308, 1.5e308i) keeps parts a double holds",
         .input = {OpId::Add, {Value{Complex(1.5e308, 0.0)}, Value{Complex(0.0, 1.5e308)}}},
         .expected = Value{Complex(1.5e308, 1.5e308)}},
        // An infinite operand stays inf+infi: the inf came in, it did not escape.
        {.id = "mul(inf+infi, 2) keeps an infinite operand's Complex",
         .input =
             {OpId::Mul,
              {Value{Complex(
                   std::numeric_limits<double>::infinity(),
                   std::numeric_limits<double>::infinity())},
               Value{Complex(2.0, 0.0)}}},
         .expected = Value{Complex(
             std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity())}},
        // A log the exact kernel refused, from the operands' exact parts.
        {.id = "log :: 1000000000000000001/1000000000000000000 at base 2",
         .input =
             {OpId::Log,
              {Value{Rational(1000000000000000001, 1000000000000000000)}, Value{Rational(2)}}},
         .expected = Value{1.4426950408889633e-18}},
        {.id = "log :: 2 at base 1000000000000000001/1000000000000000000",
         .input =
             {OpId::Log,
              {Value{Rational(2)}, Value{Rational(1000000000000000001, 1000000000000000000)}}},
         .expected = Value{6.931471805599453e+17}},
        {.id = "log :: 4/3 at base 3",
         .input = {OpId::Log, {Value{Rational(4, 3)}, Value{Rational(3)}}},
         .expected = Value{0.2618595071429149}},
        // A negative base too: a cast rounds a fraction near 1 to 1 and loses it (#301).
        {.id = "log :: 1000000000000000001/1000000000000000000 at base -2",
         .input =
             {OpId::Log,
              {Value{Rational(1000000000000000001, 1000000000000000000)}, Value{Rational(-2)}}},
         .expected = Value{Complex(6.697037057542149e-20, -3.0353383827943707e-19)}},
        {.id = "log :: 5 at base -1000000000000000001/1000000000000000000",
         .input =
             {OpId::Log,
              {Value{Rational(5)}, Value{Rational(-1000000000000000001, 1000000000000000000)}}},
         .expected = Value{Complex(1.6307015428667623e-19, -0.5122999987267761)}},
        {.id = "log :: -1000000000000000001/1000000000000000000 at base -1",
         .input =
             {OpId::Log,
              {Value{Rational(-1000000000000000001, 1000000000000000000)}, Value{Rational(-1)}}},
         .expected = Value{Complex(1.0, -3.1830988618379065e-19)}},
        {.id = "log :: 1/4 at base -1/2",
         .input = {OpId::Log, {Value{Rational(1, 4)}, Value{Rational(-1, 2)}}},
         .expected = Value{Complex(0.09284064709081626, 0.4207872484158604)}},
        {.id = "log :: -1/8 at base -1/2",
         .input = {OpId::Log, {Value{Rational(-1, 8)}, Value{Rational(-1, 2)}}},
         .expected = Value{Complex(1.0928406470908163, 0.4207872484158604)}},
    };

    for (const auto &tc : range_promotion_value_cases) {
        test_detail::with_case(ctx, std::string("apply :: ") + tc.id, [&] {
            const Calculator c;
            const Value r = apply(c, tc.input.op, tc.input.args, Calculator::AngleUnit::RAD);
            EXPECT_EQ(ctx, r, tc.expected);
        });
    }

    // Past 2^53 the cast to double would drop its last digits. A BigReal's guard digits are off
    // flint's past its 50th, so the compare is relative, as the trig kernels' is.
    test_detail::with_case(ctx, "apply :: sin(2^62+1) is its exact value", [&] {
        const Calculator c;
        const Value r = apply(
            c, OpId::Sin, {Value{std::int64_t{4611686018427387905}}}, Calculator::AngleUnit::RAD);
        const BigReal want(
            "-0.97830074185441864170250693006314680622369361661492756404495938958101186381106713");
        EXPECT_TRUE(ctx, approx_big(std::get<BigReal>(r), want, BigReal("1e-48")));
    });

    // A pole: master's Math error, which the BigInt retry leaves as it is.
    TEST_CASE(ctx, "apply :: fact(-1) is an error", {
        const Calculator c;
        EXPECT_THROWS(ctx, apply(c, OpId::Fact, {Value{Rational(-1)}}, Calculator::AngleUnit::RAD));
    });

    // Base 1 has no log at any value; the double path divides by its log of zero (#301).
    TEST_CASE(ctx, "apply :: log of -5 at base 1 is an error", {
        EXPECT_THROWS(
            ctx,
            apply(
                Calculator{},
                OpId::Log,
                {Value{Rational(-5)}, Value{Rational(1)}},
                Calculator::AngleUnit::RAD));
    });
    // Zero has no log at any base: the retry's own check, not the double path's.
    TEST_CASE(ctx, "apply :: log of 0 at base 2 is an error", {
        EXPECT_THROWS(
            ctx,
            apply(
                Calculator{},
                OpId::Log,
                {Value{Rational(0)}, Value{Rational(2)}},
                Calculator::AngleUnit::RAD));
    });
    // A value or base that leaves the reals reaches the complex kernels, where base 1
    // divided by its log of zero (#301).
    const std::vector<ApplyRejectCase> log_base_one_cases = {
        {.id = "log of 2i at base 1",
         .input = {OpId::Log, {Value{Complex(0.0, 2.0)}, Value{std::int64_t{1}}}}},
        {.id = "log of a double -pi at base 1",
         .input = {OpId::Log, {Value{-std::numbers::pi}, Value{std::int64_t{1}}}}},
        {.id = "log of -1e400 in BigReal at base 1",
         .input = {OpId::Log, {Value{BigReal("-1e400")}, Value{std::int64_t{1}}}}},
        {.id = "log of -5 at a double base 1",
         .input = {OpId::Log, {Value{std::int64_t{-5}}, Value{1.0}}}},
        {.id = "log of 1+0i at base 1",
         .input = {OpId::Log, {Value{Complex(1.0, 0.0)}, Value{std::int64_t{1}}}}},
        {.id = "log of 1 at base 1+0i",
         .input = {OpId::Log, {Value{std::int64_t{1}}, Value{Complex(1.0, 0.0)}}}},
        {.id = "log of 5 at base 1+0i",
         .input = {OpId::Log, {Value{std::int64_t{5}}, Value{Complex(1.0, 0.0)}}}},
    };
    for (const auto &tc : log_base_one_cases) {
        test_detail::with_case(ctx, std::string("apply :: ") + tc.id + " is an error", [&] {
            EXPECT_THROWS(
                ctx, apply(Calculator{}, tc.input.op, tc.input.args, Calculator::AngleUnit::RAD));
        });
    }

    // A bare `log 8` reaches apply with one operand, so the base it falls back to lives on
    // the op's own row rather than at each of the spellings that can leave it out.
    const std::vector<DefaultCase> second_default_cases = {
        {.id = "log defaults to 10", .input = OpId::Log, .expected = 10},
        {.id = "add declares none", .input = OpId::Add, .expected = 0},
    };

    for (const auto &tc : second_default_cases) {
        test_detail::with_case(ctx, std::string("second default :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, ops::second_default_of(tc.input), tc.expected);
        });
    }

    // The table is the only place that says which ops have an exact path. Range and duplicate
    // ids are caught at compile time by index_by_id; this pins the rows themselves.
    const std::vector<RuleCase> exact_rule_cases = {
        {.id = "sin carries both phases", .input = OpId::Sin, .expected = {true, true}},
        {.id = "cos carries both phases", .input = OpId::Cos, .expected = {true, true}},
        {.id = "tan carries both phases", .input = OpId::Tan, .expected = {true, true}},
        {.id = "tanh carries neither", .input = OpId::Tanh, .expected = {false, false}},
        {.id = "add carries neither", .input = OpId::Add, .expected = {false, false}},
        {.id = "exp carries the token phase", .input = OpId::Exp, .expected = {true, false}},
        {.id = "pow carries the latex phase", .input = OpId::Pow, .expected = {false, false, true}},
        {.id = "log carries the latex phase", .input = OpId::Log, .expected = {false, false, true}},
        {.id = "root carries the latex phase",
         .input = OpId::Root,
         .expected = {false, false, true}},
        {.id = "sqr carries the token phase", .input = OpId::Sqr, .expected = {true, false}},
        {.id = "cube carries the token phase", .input = OpId::Cube, .expected = {true, false}},
        {.id = "recip carries the token phase", .input = OpId::Recip, .expected = {true, false}},
        {.id = "sqrt carries the token phase", .input = OpId::Sqrt, .expected = {true, false}},
        {.id = "cbrt carries the token phase", .input = OpId::Cbrt, .expected = {true, false}},
    };

    for (const auto &tc : exact_rule_cases) {
        test_detail::with_case(ctx, std::string("exact rule table :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, tcalc::eval::exact::token_rule(tc.input) != nullptr, tc.expected.token);
            EXPECT_EQ(ctx, tcalc::eval::exact::value_rule(tc.input) != nullptr, tc.expected.value);
            EXPECT_EQ(ctx, tcalc::eval::exact::latex_rule(tc.input) != nullptr, tc.expected.latex);
        });
    }

    // A power or a root of e runs as exp of its exponent (#241); the double e raised to it is
    // off by the exponent times e's own error. A wrapped base and a wrapped log base keep their
    // exact identities, and a base that is not e itself is left to the power.
    const std::vector<EvalCase> e_power_cases = {
        {.id = "e squared", .input = "e²", .expected = Value{7.38905609893065}},
        {.id = "e in parens squared", .input = "(e)²", .expected = Value{7.38905609893065}},
        {.id = "e cubed", .input = "e³", .expected = Value{20.085536923187668}},
        {.id = "e in two parens cubed", .input = "((e))³", .expected = Value{20.085536923187668}},
        {.id = "cube root sign on e", .input = "³√e", .expected = Value{1.3956124250860895}},
        {.id = "cbrt call on e", .input = "cbrt(e)", .expected = Value{1.3956124250860895}},
        {.id = "cbrt call on e in parens",
         .input = "cbrt((e))",
         .expected = Value{1.3956124250860895}},
        {.id = "e in parens to its ln", .input = "(e)^{ln(5)}", .expected = Value{std::int64_t{5}}},
        {.id = "ten in parens to its log",
         .input = "(10)^{log(5)}",
         .expected = Value{std::int64_t{5}}},
        {.id = "e in parens to its based log",
         .input = "(e)^{log_{e}(5)}",
         .expected = Value{std::int64_t{5}}},
        {.id = "ten in parens to its based log",
         .input = "(10)^{log_{10}(5)}",
         .expected = Value{std::int64_t{5}}},
        {.id = "log of a power under a wrapped base",
         .input = "log_{(e)}(e^{5})",
         .expected = Value{std::int64_t{5}}},
        {.id = "log of a wrapped power base",
         .input = "log_{e}((e)^{5})",
         .expected = Value{std::int64_t{5}}},
        {.id = "log of a power of two under a wrapped base",
         .input = "log_{(2)}(2^{62})",
         .expected = Value{std::int64_t{62}}},
        {.id = "minus e in parens is no e",
         .input = "(-e)^{2}",
         .expected = Value{7.3890560989306495}},
        // The flat root e⌄n has e as an operand on the walk's stack, where it is already a
        // double; the walk keeps which slots still hold e itself, and an op that consumed e (e!)
        // clears its slot.
        {.id = "a flat seventieth degree",
         .input = "(e)⌄(1/70)",
         .expected = Value{2.515438670919167e+30}},
        {.id = "a root of a root of e", .input = "e⌄e⌄2", .expected = Value{1.8340573791984875}},
        {.id = "e as its own degree", .input = "e⌄e", .expected = Value{1.444667861009766}},
        {.id = "a factorial consumes e", .input = "e!⌄3", .expected = Value{1.6211794079207502}},
        {.id = "e left of a sum is no base",
         .input = "e + 2⌄3",
         .expected = Value{3.978202878353918}},
    };

    for (const auto &tc : e_power_cases) {
        test_detail::with_case(ctx, std::string("e power :: ") + tc.id, [&] {
            const Calculator c;
            EXPECT_EQ(ctx, eval_text(c, tc.input), tc.expected);
        });
    }

    // e² is taken by the token lookahead as one operand, so its root is the root of exp(2).
    test_detail::with_case(ctx, "e flat root :: a squared e is no base", [&] {
        const Calculator c;
        EXPECT_EQ(
            ctx,
            eval_text(c, "e²⌄3"),
            apply(
                c,
                OpId::Root,
                std::vector<Value>{eval_text(c, "exp(2)"), Value{Rational(kCube)}},
                kRad));
    });

    // A list degree is exp's error, as e^{[1, 2]} is: the root never runs.
    test_detail::with_case(ctx, "e flat root :: a list degree names exp", [&] {
        const Calculator c;
        EXPECT_THROWS(ctx, eval_text(c, "(e)⌄([1, 2])"));
        try {
            eval_text(c, "(e)⌄([1, 2])");
        } catch (const CalculatorError &e) {
            EXPECT_EQ(ctx, std::string(e.what()), std::string("unsupported operand type for exp"));
            EXPECT_EQ(ctx, e.kind(), ErrorKind::MathErr);
        }
    });

    // The keypad root writes a latex token with no flat spelling, so its degree row is built
    // here. An empty degree is the square root, which the rule leaves to latex_operands.
    const std::vector<RowEvalCase> e_latex_root_cases = {
        {.id = "a seventieth degree",
         .input = {N("1"), Op_(OpId::Div), N("70")},
         .expected = Value{2.515438670919167e+30}},
        {.id = "an empty degree is the square root",
         .input = {},
         .expected = Value{1.6487212707001282}},
    };

    for (const auto &tc : e_latex_root_cases) {
        test_detail::with_case(ctx, std::string("e latex root :: ") + tc.id, [&] {
            const std::vector<Token> row = {Token{
                TokenKind::Latex,
                tcalc::parser::LatexToken{
                    tcalc::parser::LatexKind::Root,
                    OpId::Root,
                    {Co(tcalc::consts::ConstId::EulerNumber)},
                    tc.input},
                0,
                0}};
            const Calculator c;
            EXPECT_EQ(ctx, eval_row(row, c, kRad), tc.expected);
        });
    }

    // The Rational kernel throws on overflow (denominator past int64); apply retries
    // in BigReal and the caller gets a value, not an exception.
    TEST_CASE(
        ctx, "apply :: mul of two small rationals overflows the kernel, recovers as BigReal", {
            const Calculator c;
            const Value r = apply(
                c,
                OpId::Mul,
                {Value{Rational(1, 4000000000)}, Value{Rational(1, 4000000000)}},
                Calculator::AngleUnit::RAD);
            EXPECT_EQ(ctx, arm_of(r), Arm::Big);
            EXPECT_EQ(ctx, std::get<BigReal>(r), BigReal("6.25e-20"));
        });

    const std::vector<LitCase> literal_cases = {
        {.id = "integer", .input = "123", .expected = Value{std::int64_t{123}}},
        {.id = "decimal is exact", .input = "3.14", .expected = Value{Rational(157, 50)}},
        {.id = "one tenth is exact", .input = "0.1", .expected = Value{Rational(1, 10)}},
        {.id = "scientific with a plus exponent is an integer",
         .input = "10e+1",
         .expected = Value{std::int64_t{100}}},
        {.id = "a dotted decimal with a plus exponent is exact",
         .input = "1.5e+3",
         .expected = Value{Rational(1500)}},
        {.id = "a zero whole with a long fraction and an exponent is exact",
         .input = "0.0000000000000000001e5",
         .expected = Value{Rational(1, 100000000000000)}},
        {.id = "a decimal past a double's digits is a BigReal",
         .input = "0.1234567890123456789012",
         .expected = Value{BigReal("0.1234567890123456789012")}},
        {.id = "a zero with an exponent past int64 is zero",
         .input = "0e99999999999999999999",
         .expected = Value{std::int64_t{0}}},
        {.id = "a dotted whole value past int64 keeps its digits",
         .input = "1.0000000000123456789e20",
         .expected = Value{BigInt("100000000001234567890")}},
        {.id = "imaginary suffix", .input = "3i", .expected = Value{Complex(0.0, 3.0)}},
        {.id = "imaginary 2^53",
         .input = "9007199254740992i",
         .expected = Value{Complex(0.0, 9007199254740992.0)}},
        {.id = "a zero with a large exponent is a double",
         .input = "0.0e50",
         .expected = Value{0.0}},
        {.id = "a zero with a small exponent is exact",
         .input = "0.0e-5",
         .expected = Value{Rational(0)}},
        {.id = "a dotted 10^18 is exact",
         .input = "1.0e18",
         .expected = Value{Rational(1000000000000000000)}},
        {.id = "a dotted whole value past int64 is a BigInt",
         .input = "9.9e18",
         .expected = Value{BigInt("9900000000000000000")}},
        {.id = "a fraction past int64 digits is a double",
         .input = "0.1000000000000000000",
         .expected = Value{0.1}},
        {.id = "trailing zeros a double holds",
         .input = "1.000000000000000000000",
         .expected = Value{1.0}},
        {.id = "leading zeros of an integer", .input = "007", .expected = Value{std::int64_t{7}}},
        {.id = "leading zeros of a decimal", .input = "007.5", .expected = Value{Rational(15, 2)}},
        {.id = "an empty integer part", .input = ".5", .expected = Value{Rational(1, 2)}},
        {.id = "an empty fraction", .input = "5.", .expected = Value{Rational(5)}},
        {.id = "an empty fraction with an exponent",
         .input = "1.e5",
         .expected = Value{Rational(100000)}},
        {.id = "an uppercase exponent without a dot",
         .input = "1E5",
         .expected = Value{std::int64_t{100000}}},
        {.id = "an uppercase exponent with a dot",
         .input = "2.5E3",
         .expected = Value{Rational(2500)}},
        {.id = "an empty integer part with an exponent",
         .input = ".5e3",
         .expected = Value{Rational(500)}},
        {.id = "a plus exponent sign", .input = "1e+5", .expected = Value{std::int64_t{100000}}},
        {.id = "a zero with an empty fraction", .input = "0.e0", .expected = Value{Rational(0)}},
        {.id = "a dotted imaginary with an exponent",
         .input = "1.5e-5i",
         .expected = Value{Complex(0.0, 1.5e-5)}},
        {.id = "a bare dot", .input = ".", .expected = Value{Rational(0)}},
        {.id = "the smallest subnormal double stays a double",
         .input = "5e-324",
         .expected = Value{5e-324}},
        {.id = "an uppercase E subnormal losing digits in double is a BigReal",
         .input = "1.2345678901234E-320",
         .expected = Value{BigReal("1.2345678901234e-320")}},
        {.id = "a lowercase e subnormal losing digits in double is a BigReal",
         .input = "1.2345678901234e-320",
         .expected = Value{BigReal("1.2345678901234e-320")}},
        {.id = "a dotted zero with an underflowing exponent past int64 is zero",
         .input = "0.0e-99999999999999999999",
         .expected = Value{0.0}},
        {.id = "a power of ten past int64 is a BigInt",
         .input = "1e22",
         .expected = Value{BigInt("10000000000000000000000")}},
        {.id = "the smallest power of ten a double holds",
         .input = "1e-22",
         .expected = Value{1e-22}},
        {.id = "a power of ten a double does not hold keeps its digits",
         .input = "1e23",
         .expected = Value{BigInt("100000000000000000000000")}},
        {.id = "fifteen digits over the smallest exact power",
         .input = "123456789012345e-22",
         .expected = Value{123456789012345e-22}},
        {.id = "fifteen digits times a power past int64",
         .input = "999999999999999e22",
         .expected = Value{BigInt("9999999999999990000000000000000000000")}},
        {.id = "sixteen digits a double holds",
         .input = "1234567890123456e-5",
         .expected = Value{1234567890123456e-5}},
        {.id = "a dotted imaginary", .input = "0.5i", .expected = Value{Complex(0.0, 0.5)}},
        {.id = "a dotted imaginary with a small exponent",
         .input = "2.5e-3i",
         .expected = Value{Complex(0.0, 2.5e-3)}},
        {.id = "a subnormal written with another exponent",
         .input = "0.5e-323",
         .expected = Value{5e-324}},
        {.id = "leading zeros past fifteen digits",
         .input = "0.00000000000000000012345",
         .expected = Value{1.2345e-19}},
        {.id = "an integer past int64",
         .input = "99999999999999999999",
         .expected = Value{BigInt("99999999999999999999")}},
        {.id = "a dotted literal whose coefficient passes int64",
         .input = "9223372036854775807.5",
         .expected = Value{BigReal("9223372036854775807.5")}},
        {.id = "seventeen digits a double holds",
         .input = "30000000000000004e-17",
         .expected = Value{0.30000000000000004}},
        {.id = "seventeen digits around a dot a double holds",
         .input = "1.2345678901234567e-30",
         .expected = Value{1.2345678901234567e-30}},
        {.id = "a dotted integer past int64",
         .input = "18446744073709551616.0",
         .expected = Value{BigInt("18446744073709551616")}},
        {.id = "eighteen digits no double holds",
         .input = "300000000000000041e-18",
         .expected = Value{BigReal("0.300000000000000041")}},
        {.id = "eighteen digits below BigReal's range are zero",
         .input = "1.23456789012345678e-9999999999999999999999",
         .expected = Value{0.0}},
        // Digits and an exponent of zero or more write an integer, an int64 where it fits (#352).
        {.id = "an exponent within int64 is an int64",
         .input = "1e16",
         .expected = Value{std::int64_t{10000000000000000}}},
        {.id = "a zero with an exponent is an int64",
         .input = "0e20",
         .expected = Value{std::int64_t{0}}},
        {.id = "an exponent past int64 is a BigInt",
         .input = "1e20",
         .expected = Value{BigInt("100000000000000000000")}},
        {.id = "digits past int64 are a BigInt",
         .input = "9223372036854775808",
         .expected = Value{BigInt("9223372036854775808")}},
        {.id = "digits past int64 with an exponent keep them all",
         .input = "93326215443944152681699238856266700490715968264381621468592963895217599993229915"
                  "608941463"
                  "976156518286253697920827223758251185210916864e24",
         .expected = Value{BigInt(
             "9332621544394415268169923885626670049071596826438162146859296389521759"
             "9993229915608941463976156518286253697920827223758251185210916864000000"
             "000000000000000000")}},
        {.id = "a dotted whole value just past int64",
         .input = "1.5e19",
         .expected = Value{BigInt("15000000000000000000")}},
        {.id = "a dotted whole value further past int64",
         .input = "1.5e20",
         .expected = Value{BigInt("150000000000000000000")}},
        {.id = "a dotted zero fraction past int64",
         .input = "10000000000000000000.0",
         .expected = Value{BigInt("10000000000000000000")}},
        {.id = "a negative exponent stays a double", .input = "1e-1", .expected = Value{0.1}},
        // Past the bound the literal keeps master's BigReal.
        {.id = "an exponent past the bound is master's BigReal",
         .input = "1e5000",
         .expected = Value{BigReal("1e5000")}},
        {.id = "a huge exponent is master's BigReal",
         .input = "1e5000000000",
         .expected = Value{BigReal("1e5000000000")}},
    };

    for (const auto &tc : literal_cases) {
        test_detail::with_case(ctx, std::string("literal_value :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, read_literal(tc.input), tc.expected);
        });
    }

    // The BigReal cases assert the arm, not the value: the point is that the literal
    // did not collapse into a double.
    const std::vector<ArmCase> literal_arm_cases = {
        {.id = "an exponent past double", .input = "1e309", .expected = Arm::BigInt},
        {.id = "an exponent within the bound", .input = "1e4931", .expected = Arm::BigInt},
        {.id = "an imaginary exponent past int64", .input = "1e20i", .expected = Arm::BigCx},
        {.id = "an underflowing exponent", .input = "1e-400", .expected = Arm::Big},
        {.id = "a huge exponent does not hang", .input = "1e1000000000", .expected = Arm::Big},
        {.id = "an imaginary exponent past double", .input = "1e400i", .expected = Arm::BigCx},
        {.id = "an underflowing imaginary exponent", .input = "1e-400i", .expected = Arm::BigCx},
        {.id = "an imaginary integer past int64",
         .input = "99999999999999999999i",
         .expected = Arm::BigCx},
        {.id = "an imaginary integer past 2^53 from an exponent",
         .input = "1e300i",
         .expected = Arm::BigCx},
        {.id = "an imaginary integer past 2^53",
         .input = "9007199254740993i",
         .expected = Arm::BigCx},
        {.id = "an imaginary int64 max", .input = "9223372036854775807i", .expected = Arm::BigCx},
        {.id = "a dotted literal whose integer is past int64",
         .input = "12345678901234567890.5",
         .expected = Arm::Big},
        {.id = "leading zeros do not count toward the range",
         .input = "01e288230376151711744",
         .expected = Arm::Big},
        {.id = "an integer past int64 is not a zero",
         .input = "99999999999999999999e-400",
         .expected = Arm::Big},
        {.id = "a nonzero literal below the smallest subnormal is a BigReal",
         .input = "1e-324",
         .expected = Arm::Big},
        {.id = "an imaginary subnormal losing digits in double is a BigComplex",
         .input = "1.2345678901234E-320i",
         .expected = Arm::BigCx},
    };

    for (const auto &tc : literal_arm_cases) {
        test_detail::with_case(ctx, std::string("literal_value :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, arm_of(read_literal(tc.input)), tc.expected);
        });
    }

    // Leading zeros do not count, and an exponent at int64's edge is clamped before the
    // digit count is added to it.
    test_detail::with_case(ctx, "literal_value :: past BigReal's range", [&] {
        EXPECT_THROWS(ctx, read_literal("01e288230376151711745"));
        EXPECT_THROWS(ctx, read_literal("11e9223372036854775807"));
    });

    // Only the arm is asserted, as the literal arm table did before the row moved here.
    test_detail::with_case(ctx, "eval :: a negated imaginary int64 min is a BigComplex", [&] {
        const Calculator c;
        EXPECT_EQ(ctx, arm_of(eval_text(c, "-9223372036854775808i")), Arm::BigCx);
    });

    // A dotted decimal past double's max without an exponent promotes instead of returning inf
    // (#346); its value is whole, so it is the integer (#352).
    test_detail::with_case(
        ctx, "literal_value :: dotted overflow without exponent is a BigInt", [&] {
            const std::string huge = "1" + std::string(400, '0') + ".0";
            EXPECT_EQ(ctx, arm_of(read_literal(huge.c_str())), Arm::BigInt);
        });

    test_detail::with_case(ctx, "literal_value :: text that is not a number is rejected", [&] {
        EXPECT_THROWS(ctx, literal_value("€"));
        EXPECT_THROWS(ctx, literal_value("#"));
    });

    test_detail::with_case(ctx, "VarStore :: set, get, overwrite, unset, clear", [&] {
        VarStore env;
        EXPECT_EQ(ctx, env.get("A") == nullptr, true);
        env.set("A", Value{std::int64_t{5}});
        EXPECT_EQ(ctx, std::get<std::int64_t>(*env.get("A")), 5LL);
        env.set("A", Value{std::int64_t{7}});
        EXPECT_EQ(ctx, std::get<std::int64_t>(*env.get("A")), 7LL);
        env.unset("A");
        EXPECT_EQ(ctx, env.get("A") == nullptr, true);
        env.set("A", Value{std::int64_t{7}});
        env.clear();
        EXPECT_EQ(ctx, env.get("A") == nullptr, true);
    });

    const std::vector<EvalCase> rpn_cases = {
        {.id = "a number", .input = "42", .expected = Value{std::int64_t{42}}},
        {.id = "the imaginary unit", .input = "i", .expected = Value{Complex(0.0, 1.0)}},
        {.id = "the imaginary unit before a number",
         .input = "i3",
         .expected = Value{Complex(0.0, 3.0)}},
        {.id = "a negated imaginary literal",
         .input = "-2i",
         .expected = Value{Complex(0.0, -2.0)}},
        {.id = "precedence", .input = "2+3*4", .expected = Value{Rational(14)}},
        {.id = "a fraction", .input = "\\frac{1}{3}", .expected = Value{Rational(1, 3)}},
        {.id = "a root with no degree is square",
         .input = "\\root{9}{}",
         .expected = Value{Rational(3)}},
        {.id = "a power with no exponent is one", .input = "2^{}", .expected = Value{Rational(1)}},
        {.id = "a power", .input = "2^{10}", .expected = Value{Rational(1024)}},
        {.id = "a postfix factorial", .input = "5!", .expected = Value{std::int64_t{120}}},
        // The stack pops right operand first, so a non-commutative op is the only thing
        // that can tell the two apart.
        {.id = "the operands of a subtraction keep their order",
         .input = "41-69",
         .expected = Value{Rational(-28)}},
        {.id = "the operands of a division keep their order",
         .input = "6/2",
         .expected = Value{Rational(3)}},
        {.id = "a postfix feeds a unary", .input = "-50%", .expected = Value{Rational(-1, 2)}},
        {.id = "a chain of unaries", .input = "--5", .expected = Value{Rational(5)}},
        {.id = "a chain of postfixes", .input = "50%%", .expected = Value{Rational(1, 200)}},
        // A fractional exponent is an exact root when the root is rational, and only then.
        {.id = "a rational power that is an exact root",
         .input = "4^{\\frac{1}{2}}",
         .expected = Value{Rational(2)}},
        {.id = "a rational power that is not",
         .input = "2^{\\frac{1}{2}}",
         .expected = Value{1.4142135623730951}},
        // exp builds e in the argument's own type, so it has no integer arm; the integer
        // has to arrive as a double.
        {.id = "exp of an integer", .input = "exp(0)", .expected = Value{1.0}},
        // 1e308 is finite and normal, so nothing about the result betrays what the
        // rounding dropped. The integer runs exact instead.
        {.id = "a power at the edge of double's range",
         .input = "10^{308}",
         .expected = Value{boost::multiprecision::pow(BigInt(10), 308)}},
        // A BigInt operand keeps its arm through the ops that have one.
        {.id = "mod of a BigInt", .input = "mod(3^{200}·3,7)", .expected = Value{std::int64_t{6}}},
        {.id = "mod of a factorial sum",
         .input = "mod(100!·7+3,7)",
         .expected = Value{std::int64_t{3}}},
        // The exact layer reads a BigInt beside a fraction as it reads a BigReal (ExactFraction).
        {.id = "a BigInt by a fraction",
         .input = "3^{40}·(1/3)",
         .expected = Value{BigReal("4052555153018976267")}},
        {.id = "the root of a BigInt power",
         .input = "(2^{64})^{1/2}",
         .expected = Value{Rational(4294967296)}},
        {.id = "gcd of a BigInt product",
         .input = "gcd(3^{100}·3^{100},6)",
         .expected = Value{std::int64_t{3}}},
        // A limit past int64 is the BigInt it is (#352): the closed forms take it, and a brute
        // body counts it in BigInt.
        {.id = "a sum to a dotted literal past int64",
         .input = "\\sum_{n=1}^{1.5e19} n",
         .expected = Value{BigInt("112500000000000000007500000000000000000")}},
        {.id = "a sum to an exponent literal",
         .input = "\\sum_{n=1}^{1e16} n",
         .expected = Value{BigInt("50000000000000005000000000000000")}},
        {.id = "a sum to a power past int64",
         .input = "\\sum_{n=1}^{10^{19}} n",
         .expected = Value{BigInt("50000000000000000005000000000000000000")}},
        {.id = "a sum to a limit past int64",
         .input = "\\sum_{n=1}^{10000000000000000000} n",
         .expected = Value{BigInt("50000000000000000005000000000000000000")}},
        {.id = "a sum from a limit past int64",
         .input = "\\sum_{n=10000000000000000000}^{10000000000000000002} n",
         .expected = Value{BigInt("30000000000000000003")}},
        {.id = "a brute body past int64",
         .input = "\\sum_{n=10000000000000000000}^{10000000000000000002} mod(n,7)",
         .expected = Value{Rational(12)}},
        {.id = "a brute body from int64 past it",
         .input = "\\sum_{n=9223372036854775806}^{9223372036854775808} mod(n,7)",
         .expected = Value{Rational(7)}},
        {.id = "a brute body near BigReal's digits",
         .input = "\\sum_{n=10^{71}}^{10^{71}} mod(n,7)",
         .expected = Value{Rational(5)}},
        {.id = "a brute body past BigReal's digits",
         .input = "\\sum_{n=10^{80}}^{10^{80}+2} mod(n,7)",
         .expected = Value{Rational(9)}},
        {.id = "mod of a BigInt product",
         .input = "mod(2^{150}·2^{150},999999937)",
         .expected = Value{std::int64_t{868378523}}},
        {.id = "intdiv of a BigInt",
         .input = "intdiv(3^{200}·3,3)",
         .expected = Value{BigInt(
             "2656139888758747693387813220357796268292334526533944959745749617390924"
             "90901302182994384699044001")}},
        {.id = "a BigInt quotient", .input = "3^{200}/3^{199}", .expected = Value{std::int64_t{3}}},
        {.id = "a whole root raised past int64",
         .input = "8^{100/3}",
         .expected = Value{BigInt("1267650600228229401496703205376")}},
        {.id = "a mod of a BigInt under the line",
         .input = "mod(2^{100},7)",
         .expected = Value{std::int64_t{2}}},
        {.id = "a mod of a power by an integer literal",
         .input = "mod(2^{5},1e1)",
         .expected = Value{Rational(2)}},
        {.id = "a mod of a power by a whole double",
         .input = "mod(2^{5},100e-1)",
         .expected = Value{2.0}},
        {.id = "a fraction's root raised past int64",
         .input = "(8/27)^{100/3}",
         .expected = Value{BigReal(
             "2.459654426579829269243793995939095398017203211230619697739095096354796202415134e-"
             "18")}},
        {.id = "a sum of BigInt items narrows",
         .input = "sum(2^{64},-2^{64})",
         .expected = Value{std::int64_t{0}}},
        {.id = "a gcd past int64 plus one",
         .input = "gcd(2^{265},2^{264})+1",
         .expected = Value{BigInt(
             "2964277484475294602843417216222410441043711607440398439410114150602576"
             "1187823617")}},
    };

    for (const auto &tc : rpn_cases) {
        test_detail::with_case(ctx, std::string("eval :: ") + tc.id, [&] {
            const Calculator c;
            EXPECT_EQ(ctx, eval_text(c, tc.input), tc.expected);
        });
    }

    const std::vector<RejectCase> rpn_reject_cases = {
        {.id = "an undefined variable", .input = "Z+1", .expected = {}},
        {.id = "a call function typed bare", .input = "mod 5", .expected = {}},
        {.id = "an operator with no kernel", .input = "1==2", .expected = {}},
        // Stack discipline: an op that cannot find its operands.
        {.id = "a binary op missing its second operand", .input = "69+", .expected = {}},
        {.id = "a postfix op with no operand", .input = "%", .expected = {}},
        {.id = "an empty row", .input = "", .expected = {}},
        {.id = "a fraction with no denominator divides by zero",
         .input = "\\frac{1}{}",
         .expected = {}},
    };

    for (const auto &tc : rpn_reject_cases) {
        test_detail::with_case(ctx, std::string("eval rejects :: ") + tc.id, [&] {
            const Calculator c;
            EXPECT_THROWS(ctx, eval_text(c, tc.input));
        });
    }

    // TODO(#230): real first. A negative base has a real power when the exponent's denominator
    // is odd, and its principal complex power otherwise. A complex number set gives the
    // principal value everywhere. Expected values are mpmath at 60 digits.
    // A few ulps of a value near 1, the double's own rounding, not a slack.
    constexpr double kUlpsTol = 1e-15;
    struct NegativeBaseCase {
        const char *id;
        const char *input;
        Value expected;
        double tol;
    };
    const std::vector<NegativeBaseCase> negative_base_cases = {
        {.id = "an odd denominator is real",
         .input = "(-2)^{\\frac{2}{3}}",
         .expected = Value{1.5874010519681996},
         .tol = kUlpsTol},
        {.id = "a root of a fractional degree is the reciprocal power",
         .input = "\\root{-2}{\\frac{3}{2}}",
         .expected = Value{1.5874010519681996},
         .tol = kUlpsTol},
        {.id = "a root of a fractional degree with no exact root",
         .input = "\\root{-31}{\\frac{5}{2}}",
         .expected = Value{3.9495232751502973},
         .tol = kUlpsTol},
        {.id = "a root of a negative fractional degree",
         .input = "\\root{-2}{-\\frac{3}{2}}",
         .expected = Value{0.6299605249474366},
         .tol = kUlpsTol},
        // A degree that is not a Rational has no fraction to read, so the kernels read 1/y.
        {.id = "a computed BigReal half degree",
         .input = "\\root{-1e400}{1e400/(2e400)}",
         .expected = Value{BigReal("1e800")},
         .tol = 0},
        {.id = "a computed BigReal third degree",
         .input = "\\root{-1e400}{1e400/(3e400)}",
         .expected = Value{BigReal("-1e1200")},
         .tol = 0},
        {.id = "a computed BigReal half degree of a small radicand",
         .input = "\\root{-8}{1e400/(2e400)}",
         .expected = Value{BigReal("64")},
         .tol = 0},
        {.id = "a computed double half degree",
         .input = "\\root{-8}{1/π*π/2}",
         .expected = Value{64.0},
         .tol = 0},
        {.id = "a computed double half degree of a double radicand",
         .input = "\\root{-π}{π/π/2}",
         .expected = Value{9.869604401089358},
         .tol = kUlpsTol},
        {.id = "a unit numerator over an odd denominator is real",
         .input = "(-2)^{\\frac{1}{3}}",
         .expected = Value{-1.2599210498948732},
         .tol = kUlpsTol},
        {.id = "an even denominator is complex",
         .input = "(-4)^{\\frac{1}{2}}",
         .expected = Value{Complex(0.0, 2.0)},
         .tol = kUlpsTol},
        {.id = "a decimal just above an integer is complex",
         .input = "(-2)^{1.0000000000001}",
         .expected = Value{Complex(-2.0000000000001386, -6.283185307180022e-13)},
         .tol = kUlpsTol},
        {.id = "a decimal just below an integer is complex",
         .input = "(-2)^{0.999999999999}",
         .expected = Value{Complex(-1.9999999999986137, 6.2831853071752313e-12)},
         .tol = kUlpsTol},
        {.id = "a decimal near a third is complex",
         .input = "(-2)^{0.3333333333333}",
         .expected = Value{Complex(0.62996052494753629, 1.0911236359716302)},
         .tol = kUlpsTol},
    };

    // A tol of 0 is exact equality; otherwise the value sits within tol of the expected one.
    const auto expect_near = [&](const Value &v, const Value &expected, double tol) {
        EXPECT_EQ(ctx, v.index(), expected.index());
        if (tol == 0)
            EXPECT_EQ(ctx, v, expected);
        if (const auto *e = std::get_if<double>(&expected))
            EXPECT_TRUE(
                ctx,
                std::holds_alternative<double>(v) && std::abs(std::get<double>(v) - *e) <= tol);
        if (const auto *e = std::get_if<Complex>(&expected))
            EXPECT_TRUE(
                ctx,
                std::holds_alternative<Complex>(v) && std::abs(std::get<Complex>(v) - *e) <= tol);
    };

    for (const auto &tc : negative_base_cases) {
        test_detail::with_case(ctx, std::string("eval negative base :: ") + tc.id, [&] {
            const Calculator c;
            expect_near(eval_text(c, tc.input), tc.expected, tc.tol);
        });
    }

    // The same claims on built operands, with no text in between: the arm each operand
    // arrives in is the one the row names.
    struct NegativeBaseApplyCase {
        const char *id;
        ApplyCall input;
        Value expected;
        double tol;
    };
    const std::vector<NegativeBaseApplyCase> negative_base_apply_cases = {
        {.id = "pow :: an odd denominator is real",
         .input = {OpId::Pow, {Value{Rational(-2)}, Value{Rational(2, 3)}}},
         .expected = Value{1.5874010519681996},
         .tol = kUlpsTol},
        {.id = "pow :: a unit numerator over an odd denominator is real",
         .input = {OpId::Pow, {Value{Rational(-2)}, Value{Rational(1, 3)}}},
         .expected = Value{-1.2599210498948732},
         .tol = kUlpsTol},
        // An irrational root raised after it multiplies its error by the numerator: the
        // magnitude is the positive base's power.
        {.id = "pow :: a large numerator over an odd denominator is the magnitude's power",
         .input = {OpId::Pow, {Value{Rational(-2)}, Value{Rational(70, 3)}}},
         .expected = Value{10568983.798516532},
         .tol = 0},
        {.id = "pow :: an int64 base is the same exact base",
         .input = {OpId::Pow, {Value{std::int64_t{-2}}, Value{Rational(70, 3)}}},
         .expected = Value{10568983.798516532},
         .tol = 0},
        {.id = "pow :: a large odd denominator",
         .input = {OpId::Pow, {Value{Rational(-17)}, Value{Rational(8711, 675)}}},
         .expected = Value{-7571312841329545.0},
         .tol = 0},
        // int64 min has no magnitude in int64, so its irrational root is taken first.
        {.id = "pow :: int64 min at an irrational odd root roots first",
         .input = {OpId::Pow, {Value{Rational(kI64Min)}, Value{Rational(2, 5)}}},
         .expected = Value{38543920.841259874},
         .tol = 0},
        {.id = "root :: a fractional degree is the magnitude's power",
         .input = {OpId::Root, {Value{Rational(-2)}, Value{Rational(3, 70)}}},
         .expected = Value{10568983.798516532},
         .tol = 0},
        {.id = "pow :: an even denominator is complex",
         .input = {OpId::Pow, {Value{Rational(-4)}, Value{Rational(1, 2)}}},
         .expected = Value{Complex(0.0, 2.0)},
         .tol = kUlpsTol},
        {.id = "pow :: a decimal just above an integer is complex",
         .input =
             {OpId::Pow, {Value{Rational(-2)}, Value{Rational(10000000000001, 10000000000000)}}},
         .expected = Value{Complex(-2.0000000000001386, -6.283185307180022e-13)},
         .tol = kUlpsTol},
        {.id = "pow :: a decimal near a third is complex",
         .input =
             {OpId::Pow, {Value{Rational(-2)}, Value{Rational(3333333333333, 10000000000000)}}},
         .expected = Value{Complex(0.62996052494753629, 1.0911236359716302)},
         .tol = kUlpsTol},
        {.id = "pow :: a double exponent is complex",
         .input = {OpId::Pow, {Value{-4.0}, Value{0.5}}},
         .expected = Value{Complex(0.0, 2.0)},
         .tol = kUlpsTol},
        {.id = "root :: a fractional degree is the reciprocal power",
         .input = {OpId::Root, {Value{Rational(-2)}, Value{Rational(3, 2)}}},
         .expected = Value{1.5874010519681996},
         .tol = kUlpsTol},
        {.id = "root :: a fractional degree with no exact root",
         .input = {OpId::Root, {Value{Rational(-31)}, Value{Rational(5, 2)}}},
         .expected = Value{3.9495232751502973},
         .tol = kUlpsTol},
        {.id = "root :: a negative fractional degree",
         .input = {OpId::Root, {Value{Rational(-2)}, Value{Rational(-3, 2)}}},
         .expected = Value{0.6299605249474366},
         .tol = kUlpsTol},
        {.id = "root :: a BigReal half degree",
         .input = {OpId::Root, {Value{BigReal("-1e400")}, Value{BigReal("0.5")}}},
         .expected = Value{BigReal("1e800")},
         .tol = 0},
        {.id = "root :: a BigReal degree just under a third",
         .input =
             {OpId::Root, {Value{BigReal("-1e400")}, Value{BigReal("1e400") / BigReal("3e400")}}},
         .expected = Value{BigReal("-1e1200")},
         .tol = 0},
        {.id = "root :: a BigReal half degree of a small radicand",
         .input = {OpId::Root, {Value{Rational(-8)}, Value{BigReal("0.5")}}},
         .expected = Value{BigReal("64")},
         .tol = 0},
        {.id = "root :: a double half degree",
         .input = {OpId::Root, {Value{Rational(-8)}, Value{0.5}}},
         .expected = Value{64.0},
         .tol = 0},
        {.id = "root :: a double half degree of a double radicand",
         .input = {OpId::Root, {Value{-std::numbers::pi}, Value{0.5}}},
         .expected = Value{9.869604401089358},
         .tol = kUlpsTol},
        // #249: the degree's reciprocal does not fit int64, the correctly rounded complex.
        {.id = "root :: -1 at degree int64 min is complex",
         .input = {OpId::Root, {Value{Rational(-1)}, Value{Rational(kI64Min)}}},
         .expected = Value{Complex(1.0, -3.4061215800865545e-19)},
         .tol = 0},
        {.id = "root :: int64 min at degree int64 min is complex",
         .input = {OpId::Root, {Value{Rational(kI64Min)}, Value{Rational(kI64Min)}}},
         .expected = Value{Complex(1.0, -3.4061215800865545e-19)},
         .tol = 0},
        {.id = "root :: -8 at degree int64 min / 3 skips the real-first rewrite",
         .input = {OpId::Root, {Value{Rational(-8)}, Value{Rational(kI64Min, 3)}}},
         .expected = Value{Complex(1.0, -1.0218364740259663e-18)},
         .tol = 0},
        // #231: the degree is read exact, so its parity is not the even double it rounds to.
        {.id = "root :: a degree past 2^53 is odd",
         .input = {OpId::Root, {Value{Rational(-2)}, Value{Rational(9007199254740993)}}},
         .expected = Value{-1.0},
         .tol = 0},
        {.id = "root :: int64 min at an odd degree past 2^53",
         .input = {OpId::Root, {Value{Rational(kI64Min)}, Value{Rational(kI64Max)}}},
         .expected = Value{-1.0},
         .tol = 0},
        {.id = "root :: int64 min / 3 at degree -8 is complex",
         .input = {OpId::Root, {Value{Rational(kI64Min, 3)}, Value{Rational(-8)}}},
         .expected = Value{Complex(0.00451485998920783, -0.0018701162397455288)},
         .tol = 0},
        // #301: a negative log base is complex whatever the value's sign, python-flint values.
        {.id = "log :: 8 at base -2 is complex",
         .input = {OpId::Log, {Value{std::int64_t{8}}, Value{std::int64_t{-2}}}},
         .expected = Value{Complex(0.1392609706362244, -0.6311808726237906)},
         .tol = kUlpsTol},
        {.id = "log :: a double 8 at a double base -2 is complex",
         .input = {OpId::Log, {Value{8.0}, Value{-2.0}}},
         .expected = Value{Complex(0.1392609706362244, -0.6311808726237906)},
         .tol = kUlpsTol},
        {.id = "log :: 4 at base -2 is complex",
         .input = {OpId::Log, {Value{std::int64_t{4}}, Value{std::int64_t{-2}}}},
         .expected = Value{Complex(0.09284064709081626, -0.4207872484158604)},
         .tol = kUlpsTol},
        {.id = "log :: 5 at base -1 is complex",
         .input = {OpId::Log, {Value{std::int64_t{5}}, Value{std::int64_t{-1}}}},
         .expected = Value{Complex(0.0, -0.5122999987267761)},
         .tol = kUlpsTol},
        {.id = "log :: 5 at a double base -pi is complex",
         .input = {OpId::Log, {Value{std::int64_t{5}}, Value{-std::numbers::pi}}},
         .expected = Value{Complex(0.16479158134795802, -0.4522534335268495)},
         .tol = kUlpsTol},
    };

    for (const auto &tc : negative_base_apply_cases) {
        test_detail::with_case(ctx, std::string("apply negative base :: ") + tc.id, [&] {
            const Calculator c;
            expect_near(
                apply(c, tc.input.op, tc.input.args, Calculator::AngleUnit::RAD),
                tc.expected,
                tc.tol);
        });
    }

    // The env-reading cases need state, so they stand on their own.
    test_detail::with_case(ctx, "eval :: a variable resolves from the store", [&] {
        const Calculator c;
        session_vars().clear();
        session_vars().set("A", Value{std::int64_t{10}});
        EXPECT_EQ(ctx, eval_text(c, "A+5"), Value{Rational(15)});
    });

    // A defined A leaves the misplaced = as the only thing left to reject.
    test_detail::with_case(ctx, "eval rejects :: an assignment inside an expression", [&] {
        const Calculator c;
        session_vars().clear();
        session_vars().set("A", Value{std::int64_t{1}});
        EXPECT_THROWS(ctx, eval_text(c, "1+A=2"));
    });

    test_detail::with_case(ctx, "eval :: a constant", [&] {
        const Calculator c;
        EXPECT_EQ(ctx, arm_of(eval_text(c, "pi")), Arm::Double);
    });

    test_detail::with_case(ctx, "eval :: a subscripted constant", [&] {
        const Calculator c;
        EXPECT_EQ(ctx, arm_of(eval_text(c, "σ_{SB}")), Arm::Double);
    });

    const std::vector<EvalCase> collection_cases = {
        {.id = "arity one is grouping, not a point",
         .input = "(2+3)",
         .expected = Value{Rational(5)}},
        {.id = "implicit multiplication", .input = "2(3)", .expected = Value{Rational(6)}},
        // A bracket wraps only a collection. Around a scalar it groups, so `[5]` is 5, not
        // a one-element list.
        {.id = "a bracket around a scalar groups it",
         .input = "[5]",
         .expected = Value{std::int64_t{5}}},
        {.id = "a variadic reducer over a bracket", .input = "mean[1,2,3]", .expected = Value{2.0}},
        {.id = "a variadic reducer over its args", .input = "mean(1,2,3)", .expected = Value{2.0}},
        {.id = "a reducer over a single value",
         .input = "mean(5)",
         .expected = Value{std::int64_t{5}}},
        {.id = "a fixed-arity call", .input = "gcd(12,8)", .expected = Value{std::int64_t{4}}},
    };

    for (const auto &tc : collection_cases) {
        test_detail::with_case(ctx, std::string("eval :: ") + tc.id, [&] {
            const Calculator c;
            EXPECT_EQ(ctx, eval_text(c, tc.input), tc.expected);
        });
    }

    const std::vector<RejectCase> collection_reject_cases = {
        {.id = "a list of lists", .input = "[[1,2]]", .expected = {}},
        {.id = "a list mixing scalars and points", .input = "[1,(2,3)]", .expected = {}},
        {.id = "an empty point", .input = "()", .expected = {}},
        {.id = "a fixed-arity call with too few args", .input = "mod(5)", .expected = {}},
        {.id = "a fixed-arity call given a collection", .input = "mod([1,2],3)", .expected = {}},
        {.id = "a brace group of arity two", .input = "{1,2}", .expected = {}},
    };

    for (const auto &tc : collection_reject_cases) {
        test_detail::with_case(ctx, std::string("eval rejects :: ") + tc.id, [&] {
            const Calculator c;
            EXPECT_THROWS(ctx, eval_text(c, tc.input));
        });
    }

    // Shape assertions do not fit the value table.
    test_detail::with_case(ctx, "eval :: a list", [&] {
        const Calculator c;
        const Value v = eval_text(c, "[1,2,3]");
        EXPECT_EQ(ctx, arm_of(v), Arm::Coll);
        EXPECT_EQ(ctx, std::get<Collection>(v).items().size(), 3U);
    });

    test_detail::with_case(ctx, "eval :: a point", [&] {
        const Calculator c;
        const Value v = eval_text(c, "(1,2)");
        EXPECT_EQ(ctx, std::get<Collection>(v).kind, CollectionKind::Point);
    });

    test_detail::with_case(ctx, "eval :: an angle-taking call gets the unit", [&] {
        const Calculator c;
        EXPECT_EQ(ctx, eval_text(c, "sin(90)", Calculator::AngleUnit::DEG), Value{Rational(1)});
    });

    // Exact values across all angle units: rational multiples of pi in radians, and Niven
    // angles in degrees/grad, where the double kernel alone would miss (e.g. sin(pi) by ~1.22e-16).
    const auto deg = Calculator::AngleUnit::DEG;
    const auto grad = Calculator::AngleUnit::GRAD;
    const std::vector<UnitEvalCase> exact_trig_cases = {
        {.id = "sin(π)", .input = {"sin(π)", kRad}, .expected = Value{Rational(0)}},
        {.id = "sin π", .input = {"sin π", kRad}, .expected = Value{Rational(0)}},
        {.id = "sin(2π)", .input = {"sin(2π)", kRad}, .expected = Value{Rational(0)}},
        {.id = "cos(π)", .input = {"cos(π)", kRad}, .expected = Value{Rational(-1)}},
        {.id = "cos(π/2)", .input = {"cos(π/2)", kRad}, .expected = Value{Rational(0)}},
        {.id = "sin(π/6)", .input = {"sin(π/6)", kRad}, .expected = Value{Rational(1, 2)}},
        {.id = "sin(\\frac{π}{6})",
         .input = {"sin(\\frac{π}{6})", kRad},
         .expected = Value{Rational(1, 2)}},
        {.id = "cos(π/3)", .input = {"cos(π/3)", kRad}, .expected = Value{Rational(1, 2)}},
        {.id = "tan(π/4)", .input = {"tan(π/4)", kRad}, .expected = Value{Rational(1)}},
        {.id = "sin(1000π)", .input = {"sin(1000π)", kRad}, .expected = Value{Rational(0)}},
        {.id = "2sin(π/6)", .input = {"2sin(π/6)", kRad}, .expected = Value{Rational(1)}},
        {.id = "sin(30)", .input = {"sin(30)", deg}, .expected = Value{Rational(1, 2)}},
        {.id = "sin 30", .input = {"sin 30", deg}, .expected = Value{Rational(1, 2)}},
        {.id = "cos(60)", .input = {"cos(60)", deg}, .expected = Value{Rational(1, 2)}},
        {.id = "cos(120)", .input = {"cos(120)", deg}, .expected = Value{Rational(-1, 2)}},
        {.id = "cos(90)", .input = {"cos(90)", deg}, .expected = Value{Rational(0)}},
        {.id = "tan(45)", .input = {"tan(45)", deg}, .expected = Value{Rational(1)}},
        {.id = "sin(100) grad", .input = {"sin(100)", grad}, .expected = Value{Rational(1)}},
        // The point of an exact result type: the exactness survives into what surrounds it.
        {.id = "2sin(30)", .input = {"2sin(30)", deg}, .expected = Value{Rational(1)}},
        // A BigInt angle is read from its exact value, as a power past the line is from its tokens.
        {.id = "sin(2^{150}*2^{150})",
         .input = {"sin(2^{150}*2^{150})", kRad},
         .expected = Value{BigReal(
             "0.977262521069356777174045133872490241729942002492817437137082677873957514")}},
        {.id = "sin(2^{150}*2^{150}) deg",
         .input = {"sin(2^{150}*2^{150})", deg},
         .expected = Value{BigReal(
             "0.6946583704589972866564062994226862299198135259861862337896236892"
             "0012308595299452")}},
    };
    for (const auto &tc : exact_trig_cases) {
        test_detail::with_case(ctx, std::string("exact trig :: ") + tc.id, [&] {
            const Calculator c;
            EXPECT_EQ(ctx, eval_text(c, tc.input.src, tc.input.unit), tc.expected);
        });
    }

    // A rational half-turn with an undefined tangent must still throw, in either unit.
    const std::vector<UnitRejectCase> exact_trig_reject_cases = {
        {.id = "tan(π/2)", .input = {"tan(π/2)", kRad}, .expected = {}},
        {.id = "tan(90)", .input = {"tan(90)", deg}, .expected = {}},
        // 2000! is past the BigInt bound, a BigReal past its exact digits.
        {.id = "sin(2000!)", .input = {"sin(2000!)", kRad}, .expected = {}},
    };
    for (const auto &tc : exact_trig_reject_cases) {
        test_detail::with_case(ctx, std::string("exact trig :: ") + tc.id, [&] {
            const Calculator c;
            EXPECT_THROWS(ctx, eval_text(c, tc.input.src, tc.input.unit));
        });
    }

    // Misses that must still answer, on the double path: no rational half-turn, no constant
    // at all, or (degrees) an argument outside the Niven table.
    const std::vector<UnitArmCase> exact_trig_arm_cases = {
        {.id = "sin(π/5) is not a rational half-turn",
         .input = {"sin(π/5)", kRad},
         .expected = Arm::Double},
        {.id = "sin(2) has no constant at all", .input = {"sin(2)", kRad}, .expected = Arm::Double},
        {.id = "sin(20) misses the Niven table",
         .input = {"sin(20)", deg},
         .expected = Arm::Double},
        // -9223372036854775807-1 lands on an int64 Rational whose numerator is exactly
        // INT64_MIN; that used to reach std::gcd and abort. Past 2^53 it takes the BigInt arm.
        {.id = "an INT64_MIN numerator does not abort",
         .input = {"sin(-9223372036854775807-1)", deg},
         .expected = Arm::Big},
        // A multiple of pi past int64 leaves the half-turn rule for the angle path, which reads pi
        // as a double: the value is #338's, the row pins that it is no crash.
        {.id = "a multiple of pi past int64 takes the angle path",
         .input = {"sin(10^{20}π)", Calculator::AngleUnit::RAD},
         .expected = Arm::Big},
    };
    for (const auto &tc : exact_trig_arm_cases) {
        test_detail::with_case(ctx, std::string("exact trig :: ") + tc.id, [&] {
            const Calculator c;
            EXPECT_EQ(ctx, arm_of(eval_text(c, tc.input.src, tc.input.unit)), tc.expected);
        });
    }

    // A constant stored in a variable loses its identity at assignment, because the store holds
    // a Value. Asserted so the limitation is deliberate and visible, not a silent gap.
    test_detail::with_case(ctx, "exact trig :: a stored constant is not symbolic", [&] {
        const Calculator c;
        session_vars().clear();
        session_vars().set("A", tcalc::eval::const_value(tcalc::consts::ConstId::Pi));
        EXPECT_EQ(ctx, std::holds_alternative<double>(eval_text(c, "sin(A)")), true);
        session_vars().clear();
    });

    // evaluate() carries state, so its cases run in sequence rather than from one table.
    test_detail::with_case(ctx, "evaluate :: an assignment stores and returns", [&] {
        const Calculator c;
        session_vars().clear();
        EXPECT_EQ(ctx, eval_source(c, "A=2+3"), Value{Rational(5)});
        EXPECT_EQ(ctx, *session_vars().get("A"), Value{Rational(5)});
    });

    test_detail::with_case(ctx, "evaluate :: a stored variable is readable on the next row", [&] {
        const Calculator c;
        session_vars().clear();
        eval_source(c, "A=10");
        EXPECT_EQ(ctx, eval_source(c, "A*2"), Value{Rational(20)});
    });

    test_detail::with_case(ctx, "evaluate :: a subscripted variable", [&] {
        const Calculator c;
        session_vars().clear();
        eval_source(c, "x_{1}=7");
        EXPECT_EQ(ctx, eval_source(c, "x_{1}+1"), Value{Rational(8)});
    });

    test_detail::with_case(ctx, "evaluate :: a row with no assignment is just evaluated", [&] {
        const Calculator c;
        session_vars().clear();
        EXPECT_EQ(ctx, eval_source(c, "2+3*4"), Value{Rational(14)});
    });

    // The message is the contract: it is what the user reads, and it is asserted verbatim.
    const std::vector<MsgCase> assignment_reject_cases = {
        {.id = "an operator as the target",
         .input = "%=2",
         .expected = "% is an operator, use another letter"},
        {.id = "a call function as the target",
         .input = "sin=2",
         .expected = "sin is an operator, use another letter"},
        {.id = "a constant as the target",
         .input = "π=2",
         .expected = "π is defined as a constant, use another letter"},
        {.id = "a one-letter constant as the target",
         .input = "e=2",
         .expected = "e is defined as a constant, use another letter"},
        {.id = "a subscripted constant as the target",
         .input = "σ_{SB}=1",
         .expected = "σ_SB is defined as a constant, use another letter"},
        {.id = "a subscript over a non-letter",
         .input = "2_{3}=4",
         .expected = "left of = must be a single letter (A-Za-z)"},
        {.id = "an empty right-hand side", .input = "A=", .expected = "assignment has no value"},
    };

    for (const auto &tc : assignment_reject_cases) {
        test_detail::with_case(ctx, std::string("evaluate rejects :: ") + tc.id, [&] {
            const Calculator c;
            session_vars().clear();
            EXPECT_THROWS(ctx, eval_source(c, tc.input));
            try {
                eval_source(c, tc.input);
            } catch (const CalculatorError &e) {
                EXPECT_EQ(ctx, std::string(e.what()), std::string(tc.expected));
                EXPECT_EQ(ctx, e.kind(), ErrorKind::Invalid);
            }
        });
    }

    // An `=` anywhere but second position is not an assignment, so it reaches the walk.
    test_detail::with_case(ctx, "evaluate rejects :: a leading =", [&] {
        const Calculator c;
        session_vars().clear();
        EXPECT_THROWS(ctx, eval_source(c, "=5"));
    });

    // =========================================================================
    // Normalizations
    // =========================================================================
    const std::vector<NormCase> norm_cases = {

        {.id = "double sub to add",
         .input = {N("1"), Op_(OpId::Sub), Op_(OpId::Sub), N("2")},
         .expected = {N("1"), Op_(OpId::Add), N("2")}},

        {.id = "add sub to sub",
         .input = {N("1"), Op_(OpId::Add), Op_(OpId::Sub), N("2")},
         .expected = {N("1"), Op_(OpId::Sub), N("2")}},

        {.id = "mixed sign collapse",
         .input =
             {N("1"),
              Op_(OpId::Add),
              Op_(OpId::Sub),
              Op_(OpId::Sub),
              Op_(OpId::Sub),
              Op_(OpId::Add),
              Op_(OpId::Add),
              Op_(OpId::Sub),
              Op_(OpId::Sub),
              Op_(OpId::Add),
              Op_(OpId::Add),
              N("2")},
         .expected = {N("1"), Op_(OpId::Sub), N("2")}},

        {.id = "add then negate kept",
         .input = {N("1"), Op_(OpId::Add), Op_(OpId::Negate), N("2")},
         .expected = {N("1"), Op_(OpId::Add), Op_(OpId::Negate), N("2")}},

        // Implicit multiplications
        {.id = "implicit mul before paren",
         .input = {N("2"), Pp({EN("3")})},
         .expected = {N("2"), Op_(OpId::Mul), Pp({EN("3")})}},

        {.id = "implicit mul after postfix",
         .input = {N("3"), Op_(OpId::Fact), N("2")},
         .expected = {N("3"), Op_(OpId::Fact), Op_(OpId::Mul), N("2")}}};

    for (std::size_t i = 0; i < norm_cases.size(); ++i) {
        const auto &tc = norm_cases[i];
        test_detail::with_case(ctx, std::string("normalize :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, tcalc::eval::normalize(tc.input), tc.expected);
        });
    }

    test_detail::with_case(ctx, "normalize :: no implicit mult between sum and its body", [&] {
        const auto raw = tcalc::parser::tokenize("\\sum_{n=1}^{3} n").tokens;
        const auto norm = tcalc::eval::normalize(raw);
        const bool has_mul = std::ranges::any_of(norm, [](const Token &t) {
            return t.kind == TokenKind::Op && std::get<OpToken>(t.data).op_id == OpId::Mul;
        });
        EXPECT_EQ(ctx, has_mul, false);
    });

    test_detail::with_case(ctx, "normalize :: implicit mult before a sum", [&] {
        const auto raw = tcalc::parser::tokenize("2\\sum_{n=1}^{3} n").tokens;
        const auto norm = tcalc::eval::normalize(raw);
        // Expect a Mul inserted between N(2) and the Sum: 2 · Σ…
        const bool mul_before_sum = norm.size() >= 2 && norm[1].kind == TokenKind::Op &&
                                    std::get<OpToken>(norm[1].data).op_id == OpId::Mul &&
                                    norm[2].kind == TokenKind::Latex;
        EXPECT_EQ(ctx, mul_before_sum, true);
    });

    test_detail::with_case(ctx, "normalize :: body is the term, not the first operand", [&] {
        // \sum 2n + 5 must group `2n`, never just `2`.
        const auto out =
            tcalc::eval::normalize(tcalc::parser::tokenize("\\sum_{n=1}^{3} 2n + 5").tokens);
        // [Sum, Paren(2 * n), Add, 5]
        EXPECT_EQ(ctx, out.size(), std::size_t{4});
        EXPECT_EQ(ctx, out[1].kind == TokenKind::Paren, true);
        const auto &group = std::get<tcalc::parser::ParenToken>(out[1].data);
        const auto &body = std::get<std::vector<Token>>(group.elements.at(0));
        EXPECT_EQ(ctx, body.size(), std::size_t{3}); // 2 . n
        EXPECT_EQ(ctx, out[2].kind == TokenKind::Op, true);
    });

    test_detail::with_case(ctx, "normalize :: unary and postfix stay inside the body", [&] {
        // -n! is all body; only the + terminates it.
        const auto out =
            tcalc::eval::normalize(tcalc::parser::tokenize("\\sum_{n=1}^{3}-n!+5").tokens);
        EXPECT_EQ(ctx, out.size(), std::size_t{4});
        const auto &group = std::get<tcalc::parser::ParenToken>(out[1].data);
        const auto &body = std::get<std::vector<Token>>(group.elements.at(0));
        EXPECT_EQ(ctx, body.size(), std::size_t{3}); // Negate, n, Fact
    });

    test_detail::with_case(ctx, "normalize :: implicit mult lands before the sum, not inside", [&] {
        const auto out =
            tcalc::eval::normalize(tcalc::parser::tokenize("2\\sum_{n=1}^{3} n").tokens);
        // [2, Mul, Sum, n] : the Mul is between 2 and the sum; n passes through unwrapped
        EXPECT_EQ(ctx, out.size(), std::size_t{4});
        EXPECT_EQ(ctx, out[1].kind == TokenKind::Op, true);
        EXPECT_EQ(ctx, std::get<OpToken>(out[1].data).op_id == OpId::Mul, true);
        EXPECT_EQ(ctx, out[3].kind == TokenKind::Char, true);
    });

    test_detail::with_case(ctx, "normalize :: one plus closes every open body", [&] {
        const auto out = tcalc::eval::normalize(
            tcalc::parser::tokenize("\\sum_{i=1}^{2} \\sum_{j=1}^{2} j + 5").tokens);
        // [Sum_i, Paren([Sum_j, j]), Add, 5]
        EXPECT_EQ(ctx, out.size(), std::size_t{4});
        const auto &outer = std::get<tcalc::parser::ParenToken>(out[1].data);
        const auto &outer_body = std::get<std::vector<Token>>(outer.elements.at(0));
        EXPECT_EQ(ctx, outer_body.size(), std::size_t{2}); // Sum_j, j
        // j is an alias of the imaginary-unit constant, so it tokenizes as Const, not Char;
        // either way it passes through unwrapped, not TokenKind::Paren.
        EXPECT_EQ(ctx, outer_body[1].kind == TokenKind::Const, true);
    });

    test_detail::with_case(
        ctx, "normalize :: a sum with nothing after it gets an empty group", [&] {
            const auto out =
                tcalc::eval::normalize(tcalc::parser::tokenize("\\sum_{n=1}^{5}").tokens);
            EXPECT_EQ(ctx, out.size(), std::size_t{2});
            const auto &group = std::get<tcalc::parser::ParenToken>(out[1].data);
            EXPECT_EQ(ctx, group.elements.empty(), true);
        });

    test_detail::with_case(ctx, "normalize :: a single-token body passes through unwrapped", [&] {
        // A user paren is already one complete token: it passes straight through, not
        // wrapped a second time.
        const auto paren_body =
            tcalc::eval::normalize(tcalc::parser::tokenize("\\sum_{n=1}^{5} (n^{2}+2)").tokens);
        EXPECT_EQ(ctx, paren_body.size(), std::size_t{2});
        EXPECT_EQ(ctx, paren_body[1].kind == TokenKind::Paren, true);
        const auto &group = std::get<tcalc::parser::ParenToken>(paren_body[1].data);
        EXPECT_EQ(ctx, group.elements.size(), std::size_t{1}); // the user's own group
        const auto &row = std::get<std::vector<Token>>(group.elements.at(0));
        EXPECT_EQ(ctx, row.size(), std::size_t{3}); // n^2, +, 2 inside the user's paren

        // n^{2} tokenizes as one Pow LatexToken (the base folds in at tokenize time), so
        // it too passes through unwrapped: no synthetic paren at all.
        const auto pow_body =
            tcalc::eval::normalize(tcalc::parser::tokenize("\\sum_{n=1}^{5} n^{2}").tokens);
        EXPECT_EQ(ctx, pow_body.size(), std::size_t{2});
        EXPECT_EQ(ctx, pow_body[1].kind == TokenKind::Latex, true);

        // A trailing + still closes the body at Add precedence, but the token right after
        // Sum stays the bare Pow, no wrapper introduced just because it once had a +.
        const auto bare =
            tcalc::eval::normalize(tcalc::parser::tokenize("\\sum_{n=1}^{5} n^{2}+2").tokens);
        EXPECT_EQ(ctx, bare.size(), std::size_t{4}); // Sum, n^2, Add, 2
        EXPECT_EQ(ctx, bare[1].kind == TokenKind::Latex, true);
    });

    // Shuntifications
    const std::vector<ShuntCase> shunt_cases = {

        {.id = "basic precedence",
         .input =
             {
                 N("1"),
                 Op_(OpId::Add),
                 N("2"),
                 Op_(OpId::Mul),
                 N("3"),
                 Op_(OpId::Pow),
                 N("4"),
             },
         .expected =
             {
                 N("1"),
                 N("2"),
                 N("3"),
                 N("4"),
                 Op_(OpId::Pow),
                 Op_(OpId::Mul),
                 Op_(OpId::Add),
             }},

        {.id = "pow right assoc",
         .input =
             {
                 N("2"),
                 Op_(OpId::Pow),
                 N("3"),
                 Op_(OpId::Pow),
                 N("4"),
             },
         .expected =
             {
                 N("2"),
                 N("3"),
                 N("4"),
                 Op_(OpId::Pow),
                 Op_(OpId::Pow),
             }},

        {.id = "unary before func",
         .input =
             {
                 Op_(OpId::Sin),
                 Op_(OpId::Negate),
                 N("2"),
             },
         .expected =
             {
                 N("2"),
                 Op_(OpId::Negate),
                 Op_(OpId::Sin),
             }},

        {.id = "implicit mul after paren",
         // Under unified ParenToken model, shunting_yard treats ParenToken as a
         // single opaque operand (push to output). Implicit Mul is inserted by
         // normalize between operand-ending N(2) and operand-starting paren.
         .input =
             {
                 N("2"),
                 Pp({EV({N("3"), Op_(OpId::Add), N("4")})}),
             },
         .expected =
             {
                 N("2"),
                 Pp({EV({N("3"), Op_(OpId::Add), N("4")})}),
                 Op_(OpId::Mul),
             }},

        {.id = "postfix percent precedence",
         .input =
             {
                 N("2"),
                 Op_(OpId::Pow),
                 N("3"),
                 Op_(OpId::Percent),
                 Op_(OpId::Add),
                 N("4"),
             },
         .expected =
             {
                 N("2"),
                 N("3"),
                 Op_(OpId::Percent),
                 Op_(OpId::Pow),
                 N("4"),
                 Op_(OpId::Add),
             }},

        {.id = "2c -> implicit mul",
         .input = {N("2"), Co(tcalc::consts::ConstId::SpeedOfLight)},
         .expected = {N("2"), Co(tcalc::consts::ConstId::SpeedOfLight), Op_(OpId::Mul)}},
        {.id = "implicit mul: 2 pi",
         .input = {N("2"), Co(tcalc::consts::ConstId::Pi)},
         .expected = {N("2"), Co(tcalc::consts::ConstId::Pi), Op_(OpId::Mul)}},
        {.id = "implicit mul: pi e",
         .input = {Co(tcalc::consts::ConstId::Pi), Co(tcalc::consts::ConstId::EulerNumber)},
         .expected =
             {Co(tcalc::consts::ConstId::Pi),
              Co(tcalc::consts::ConstId::EulerNumber),
              Op_(OpId::Mul)}},
        {.id = "implicit mul: a b chars",
         .input = {Ch('a'), Ch('b')},
         .expected = {Ch('a'), Ch('b'), Op_(OpId::Mul)}},
    };

    for (std::size_t i = 0; i < shunt_cases.size(); ++i) {
        const auto &tc = shunt_cases[i];
        test_detail::with_case(ctx, std::string("shunting yard :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, tcalc::eval::shunting_yard(tc.input), tc.expected);
        });
    }

    // Iterated ops: Sum / Prod semantics. Add/Mul have no Int64 arm (see the
    // arms_of static_asserts above), so every result here is Rational, matching every
    // other Add/Mul-driven case in rpn_cases (e.g. "2+3*4" -> Rational(14)).
    const Calculator c;

    test_detail::with_case(ctx, "iterated :: term rule, sum of squares", [&] {
        EXPECT_EQ(ctx, eval_text(c, "2 + \\sum_{n=1}^{5} n^{2} - 4"), Value{Rational(53)});
    });
    test_detail::with_case(ctx, "iterated :: parenthesised body", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{5} (n^{2} - 4)"), Value{Rational(35)});
    });
    test_detail::with_case(ctx, "iterated :: a single-token user paren body", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{5} (n)"), Value{Rational(15)});
    });
    test_detail::with_case(ctx, "iterated :: a user paren body is not double-wrapped", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} (n^{2}+2)"), Value{Rational(20)});
    });
    test_detail::with_case(ctx, "iterated :: a terminator right after a paren body", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} (n^{2}+2) + 5"), Value{Rational(25)});
    });
    // The term rule: a bare + terminates the body and applies to the sum's result, while
    // the same + parenthesised goes inside it and is summed per term.
    test_detail::with_case(ctx, "iterated :: a bare + applies to the sum's result", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} 2n + 5"), Value{Rational(17)});
    });
    test_detail::with_case(ctx, "iterated :: the same + parenthesised goes inside the body", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} (2n+5)"), Value{Rational(27)});
    });
    // A tighter operator (* or !) binds past a paren body into the term, unlike +.
    test_detail::with_case(ctx, "iterated :: * binds past a paren body into the term", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} (n+1)*n"), Value{Rational(20)});
    });
    test_detail::with_case(ctx, "iterated :: ! binds past a paren body into the term", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} (n+1)!"), Value{Rational(32)});
    });
    test_detail::with_case(
        ctx, "iterated :: a comma'd paren body is a point, not a pass-through", [&] {
            EXPECT_THROWS(ctx, eval_text(c, "\\sum_{n=1}^{3} (1,2)"));
            try {
                eval_text(c, "\\sum_{n=1}^{3} (1,2)");
            } catch (const CalculatorError &e) {
                EXPECT_EQ(
                    ctx, std::string(e.what()), std::string("unsupported operand type for add"));
            }
        });
    test_detail::with_case(ctx, "iterated :: an unclosed paren body still gets wrapped", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} (n"), Value{Rational(6)});
    });
    test_detail::with_case(ctx, "iterated :: plain sum and product", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{4} n^{2}"), Value{Rational(30)});
        EXPECT_EQ(ctx, eval_text(c, "\\prod_{m=1}^{4} m"), Value{Rational(24)});
    });
    test_detail::with_case(ctx, "iterated :: leading sign belongs to the body", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} -n"), Value{Rational(-6)});
    });
    test_detail::with_case(ctx, "iterated :: implicit mult before the sum", [&] {
        EXPECT_EQ(ctx, eval_text(c, "2\\sum_{n=1}^{3} n"), Value{Rational(12)});
    });
    // "i" and "j" are aliases of the imaginary-unit constant (parser/pub/consts.hpp), so
    // they tokenize as ConstToken rather than a bindable variable; "n" and "m" stand in.
    test_detail::with_case(ctx, "iterated :: two sums separated by + are independent", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{2} n + \\sum_{m=1}^{2} m"), Value{Rational(6)});
    });
    test_detail::with_case(ctx, "iterated :: adjacent sums nest", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{2} \\sum_{m=1}^{2} nm"), Value{Rational(9)});
    });

    test_detail::with_case(ctx, "iterated :: the loop variable does not leak", [&] {
        session_vars().clear();
        session_vars().set("n", Value{std::int64_t{9}});
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} n"), Value{Rational(6)});
        const Value *after = session_vars().get("n");
        EXPECT_EQ(ctx, after != nullptr && *after == Value{std::int64_t{9}}, true);
    });
    test_detail::with_case(ctx, "iterated :: an unbound loop variable stays unbound", [&] {
        session_vars().unset("q");
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{q=1}^{3} q"), Value{Rational(6)});
        EXPECT_EQ(ctx, session_vars().get("q") == nullptr, true);
    });
    test_detail::with_case(ctx, "iterated :: the body reads other session variables", [&] {
        session_vars().clear();
        session_vars().set("A", Value{std::int64_t{10}});
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} nA"), Value{Rational(60)});
    });
    test_detail::with_case(ctx, "iterated :: empty range yields the identity", [&] {
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=5}^{4} n"), Value{Rational(0)});
        EXPECT_EQ(ctx, eval_text(c, "\\prod_{n=5}^{4} n"), Value{Rational(1)});
    });
    // The message text is the contract, and the Sum/Product parametrization used to be
    // hardcoded to "Sum": pinning both ops on every path catches that regression class.
    const std::vector<MsgCase> iterated_msg_cases = {
        {.id = "sum missing body", .input = "\\sum_{n=1}^{5}", .expected = "Sum has no body."},
        {.id = "log missing its value, in a sum body",
         .input = "\\sum_{n=1}^{3} log_{2}",
         .expected = "log has no value."},
        {.id = "sine of two arguments, in a sum body",
         .input = "\\sum_{n=1}^{3} sin(n,2)",
         .expected = "sin takes 1 argument"},
        {.id = "product missing body",
         .input = "\\prod_{m=1}^{5}",
         .expected = "Product has no body."},
        {.id = "sum missing upper limit",
         .input = "\\sum_{n=1}^{} n",
         .expected = "Sum has no upper limit."},
        {.id = "product missing upper limit",
         .input = "\\prod_{m=1}^{} m",
         .expected = "Product has no upper limit."},
        {.id = "sum bad lower limit",
         .input = "\\sum_{5}^{4} n",
         .expected = "Sum limit must read variable = start."},
        {.id = "product bad lower limit",
         .input = "\\prod_{5}^{4} m",
         .expected = "Product limit must read variable = start."},
        {.id = "sum non-integer bound",
         .input = "\\sum_{n=1}^{2.5} n",
         .expected = "Sum limits must be whole numbers."},
        {.id = "sum bound of a rounded pi past int64",
         .input = "\\sum_{n=1}^{π*10^{20}} 1",
         .expected = "Sum limits must be whole numbers."},
        {.id = "product bound of a rounded root past int64",
         .input = "\\prod_{n=1}^{(√2)*10^{20}} 1",
         .expected = "Product limits must be whole numbers."},
        {.id = "product non-integer bound",
         .input = "\\prod_{m=1}^{2.5} m",
         .expected = "Product limits must be whole numbers."},
        {.id = "sum bound near an integer",
         .input = "\\sum_{n=1}^{3^{40}/(3^{39}+12)} n",
         .expected = "Sum limits must be whole numbers."},
    };

    for (const auto &tc : iterated_msg_cases) {
        test_detail::with_case(ctx, std::string("iterated rejects :: ") + tc.id, [&] {
            EXPECT_THROWS(ctx, eval_text(c, tc.input));
            try {
                eval_text(c, tc.input);
            } catch (const CalculatorError &e) {
                EXPECT_EQ(ctx, std::string(e.what()), std::string(tc.expected));
                EXPECT_EQ(ctx, e.kind(), ErrorKind::Invalid);
            }
        });
    }

    // A body the closed-form matcher declines (2n grows, no polynomial sum for a product), and a
    // divisor whose zeros are searched for over 10^{4900}. With a tiny budget the deadline fires
    // inside and reports "Undefined" instead of freezing. The whole suite otherwise runs unlimited.
    for (const char *input :
         {"\\prod_{n=1}^{999999} 2n",
          "\\sum_{n=1}^{10^{4900}} sin((2*n-10^{4899})^{3}/(2*n-10^{4899})^{3})"}) {
        test_detail::with_case(
            ctx, std::string("iterated :: early-exits on the time budget :: ") + input, [&] {
                tcalc::eval::set_eval_time_budget_ms(20);
                bool threw = false;
                try {
                    eval_text(c, input);
                } catch (const CalculatorError &e) {
                    threw = true;
                    EXPECT_EQ(
                        ctx, std::string(e.what()), std::string(tcalc::errmsg::kEvalTimedOut));
                    EXPECT_EQ(ctx, e.kind(), ErrorKind::MathErr);
                }
                tcalc::eval::set_eval_time_budget_ms(0); // restore the unlimited default
                EXPECT_EQ(ctx, threw, true);
            });
    }

    test_detail::with_case(
        ctx, "iterated :: the loop variable is restored when the body throws", [&] {
            session_vars().clear();
            session_vars().set("n", Value{std::int64_t{9}});
            EXPECT_THROWS(ctx, eval_text(c, "\\sum_{n=1}^{3} \\frac{1}{n-2}"));
            const Value *after = session_vars().get("n");
            EXPECT_EQ(ctx, after != nullptr && *after == Value{std::int64_t{9}}, true);
        });

    test_detail::with_case(ctx, "iterated :: an angle does not read the caller's variable", [&] {
        session_vars().clear();
        session_vars().set("n", Value{std::int64_t{9}});
        tcalc::eval::reset_closed_form_taken();
        const Value v = eval_text(c, "\\sum_{n=1}^{3} sin(floor(n))", kRad);
        EXPECT_EQ(ctx, std::abs(std::get<double>(v) - 1.8918884196934453) < 1e-12, true);
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), false);
    });

    test_detail::with_case(ctx, "iterated :: a closed form restores the variable", [&] {
        session_vars().clear();
        session_vars().set("n", Value{std::int64_t{9}});
        tcalc::eval::reset_closed_form_taken();
        eval_text(c, "\\sum_{n=1}^{3} sin(√(2)*n)", kRad);
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        const Value *after = session_vars().get("n");
        EXPECT_EQ(ctx, after != nullptr && *after == Value{std::int64_t{9}}, true);
    });

    test_detail::with_case(ctx, "iterated :: a closed form that raises restores the variable", [&] {
        session_vars().clear();
        session_vars().set("n", Value{std::int64_t{9}});
        EXPECT_THROWS(ctx, eval_text(c, "\\sum_{n=10^{40}}^{10^{40}+2} sin((√2)*n)", kRad));
        const Value *after = session_vars().get("n");
        EXPECT_EQ(ctx, after != nullptr && *after == Value{std::int64_t{9}}, true);
    });

    test_detail::with_case(
        ctx, "iterated :: a nested sum reusing the caller's name leaves it untouched", [&] {
            session_vars().clear();
            session_vars().set("n", Value{std::int64_t{9}});
            EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{2} \\sum_{n=1}^{2} n"), Value{Rational(6)});
            const Value *after = session_vars().get("n");
            EXPECT_EQ(ctx, after != nullptr && *after == Value{std::int64_t{9}}, true);
        });

    // Bodies the brute loop walks step by step, pinned at their value before any preparation of
    // the body: calls, collections, nested loops, exact rules, and a raw call argument exact.cpp
    // shunts on its own.
    const std::vector<UnitEvalCase> iterated_body_cases = {
        {.id = "one-argument call",
         .input = {"\\sum_{n=1}^{2} sin(90*n)", kDeg},
         .expected = Value{Rational(1)}},
        {.id = "two-argument call",
         .input = {"\\sum_{n=1}^{5} max(0.5n, 1.5)", kRad},
         .expected = Value{9.0}},
        {.id = "list reduction",
         .input = {"\\sum_{n=1}^{4} mean([0.5n, 1.5])", kRad},
         .expected = Value{5.5}},
        {.id = "nested sum",
         .input = {"\\sum_{n=1}^{4} \\sum_{m=1}^{3} (0.5n + 1.5m)", kRad},
         .expected = Value{Rational(51)}},
        {.id = "shadowed variable",
         .input = {"\\sum_{n=1}^{2} \\sum_{n=1}^{3} (0.5n)", kRad},
         .expected = Value{Rational(6)}},
        {.id = "inner empty range",
         .input = {"\\sum_{n=1}^{3} \\sum_{m=5}^{2} (0.5n + m)", kRad},
         .expected = Value{Rational(0)}},
        {.id = "call token rule",
         .input = {"\\sum_{n=1}^{3} (n * sin(π))", kRad},
         .expected = Value{Rational(0)}},
        {.id = "bare infix token rule",
         .input = {"\\sum_{n=1}^{3} (n * sin π)", kRad},
         .expected = Value{Rational(0)}},
        {.id = "mod call rule",
         .input = {"\\sum_{n=1}^{3} mod(10^{n+80}, 7)", kRad},
         .expected = Value{BigReal("15")}},
        {.id = "power of a log",
         .input = {"\\sum_{n=1}^{3} 10^{log(0.5n)}", kRad},
         .expected = Value{Rational(3)}},
        {.id = "log of a power",
         .input = {"\\sum_{n=1}^{3} log_{2}(2^{n})", kRad},
         .expected = Value{Rational(6)}},
        {.id = "root and power of e",
         .input = {"\\sum_{n=1}^{1} ((e)⌄(1/1000) - e^{1000})", kRad},
         .expected = Value{BigReal("0")}},
        {.id = "factorial in a raw call argument",
         .input = {"\\sum_{n=1}^{3} mod((n+2)!, 7)", kRad},
         .expected = Value{Rational(10)}},
    };
    const std::vector<MsgCase> iterated_body_invalid_cases = {
        {.id = "empty point", .input = "\\sum_{n=1}^{3} (1 + ())", .expected = "empty Point"},
        {.id = "empty element", .input = "\\sum_{n=1}^{3} [0.5n, ]", .expected = "empty element"},
        {.id = "undefined name before an out-of-range literal",
         .input = "\\sum_{n=1}^{3} (u + 1e99999999999999999999)",
         .expected = "undefined variable u"},
    };
    const std::vector<MsgCase> iterated_body_math_cases = {
        {.id = "point plus a number",
         .input = "\\sum_{n=1}^{3} (0.5n, 1.5)",
         .expected = "unsupported operand type for add"},
        {.id = "division by zero",
         .input = "\\sum_{n=1}^{3} (0.5 / (n - 2))",
         .expected = "Math error"},
    };
    // The message and its kind are the contract, as in iterated_msg_cases.
    const auto expect_message = [&](const char *input, const char *expected, ErrorKind kind) {
        EXPECT_THROWS(ctx, eval_text(c, input));
        try {
            eval_text(c, input);
        } catch (const CalculatorError &e) {
            EXPECT_EQ(ctx, std::string(e.what()), std::string(expected));
            EXPECT_EQ(ctx, e.kind(), kind);
        }
    };

    tcalc::eval::set_closed_forms_enabled(false);
    for (const auto &tc : iterated_body_cases)
        test_detail::with_case(ctx, std::string("iterated body :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, eval_text(c, tc.input.src, tc.input.unit), tc.expected);
        });
    for (const auto &tc : iterated_body_invalid_cases)
        test_detail::with_case(ctx, std::string("iterated body rejects :: ") + tc.id, [&] {
            expect_message(tc.input, tc.expected, ErrorKind::Invalid);
        });
    for (const auto &tc : iterated_body_math_cases)
        test_detail::with_case(ctx, std::string("iterated body rejects :: ") + tc.id, [&] {
            expect_message(tc.input, tc.expected, ErrorKind::MathErr);
        });
    // The only Malformed row: the shunt leaves + without its second operand.
    test_detail::with_case(ctx, "iterated body :: a malformed body", [&] {
        expect_message(
            "\\sum_{n=1}^{3} (n +)", "Pop operand, not operand in stack.", ErrorKind::Malformed);
    });
    tcalc::eval::set_closed_forms_enabled(true);
    test_detail::with_case(ctx, "iterated body :: a malformed body, closed forms on", [&] {
        expect_message(
            "\\sum_{n=1}^{3} (n +)", "Pop operand, not operand in stack.", ErrorKind::Malformed);
    });

    // Each inner sum has a closed form that evaluates its constant part with the outer loop's row
    // tables on. A row freed there gave sqrt(3+4) the row of sqrt(2+1), and the last case
    // 5.982365894647673.
    const std::vector<UnitEvalCase> iterated_closed_inner_cases = {
        {.id = "closed-form inner sums in a brute outer body",
         .input =
             {"\\sum_{n=1}^{3} (max(n,2)+\\sum_{m=1}^{4} sin(0.5m)+\\sum_{m=1}^{4} cos(1.5m))",
              kRad},
         .expected = Value{16.17342438738604}},
        {.id = "closed-form inner sums with paren arguments",
         .input =
             {"\\sum_{n=1}^{3} (\\sum_{m=1}^{4} sin((m+1)/2)+\\sum_{m=1}^{4} cos((m+2)/3))", kRad},
         .expected = Value{10.8312151108536}},
        {.id = "closed-form inner sums with a constant part each",
         .input =
             {"\\sum_{n=1}^{3} (max(n,2)+\\sum_{m=1}^{4} sin(√(2+1)*m)+"
              "\\sum_{m=1}^{4} sin(√(3+4)*m))",
              kRad},
         .expected = Value{7.315919080214124}},
    };
    for (const auto &tc : iterated_closed_inner_cases)
        test_detail::with_case(ctx, std::string("iterated body :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, eval_text(c, tc.input.src, tc.input.unit), tc.expected);
        });

    test_detail::with_case(ctx, "closed_forms :: value_from_big_rational lattice", [&] {
        using tcalc::eval::CppRat;
        using tcalc::eval::value_from_big_rational;
        // int64-range integer -> Rational (NOT Int64)
        EXPECT_EQ(ctx, value_from_big_rational(CppRat(15)), Value{Rational(15)});
        // small fraction -> Rational
        EXPECT_EQ(ctx, value_from_big_rational(CppRat(1, 2)), Value{Rational(1, 2)});
        // past int64 -> BigInt, exact, as `+` and the brute force give it
        const Value big = value_from_big_rational(CppRat("1000000000000000000000")); // 1e21 > int64
        EXPECT_EQ(ctx, big, Value{BigInt("1000000000000000000000")});
    });

    test_detail::with_case(ctx, "closed_forms :: faulhaber sums polynomials exactly", [&] {
        using tcalc::eval::CppRat;
        using tcalc::eval::faulhaber_sum;
        // Sum n over 1..5 = 15
        EXPECT_EQ(ctx, faulhaber_sum({CppRat(0), CppRat(1)}, 1, 5), CppRat(15));
        // Sum n^2 over 1..4 = 30
        EXPECT_EQ(ctx, faulhaber_sum({CppRat(0), CppRat(0), CppRat(1)}, 1, 4), CppRat(30));
        // Sum (n^2 - 3n) over 1..5 = 10
        EXPECT_EQ(ctx, faulhaber_sum({CppRat(0), CppRat(-3), CppRat(1)}, 1, 5), CppRat(10));
        // constant body c0 over a..b = c0*(b-a+1)
        EXPECT_EQ(ctx, faulhaber_sum({CppRat(7)}, 2, 5), CppRat(28));
        // range not starting at 1: Sum n over 3..5 = 12
        EXPECT_EQ(ctx, faulhaber_sum({CppRat(0), CppRat(1)}, 3, 5), CppRat(12));
        // large range stays exact: Sum n^2 over 1..1000000
        EXPECT_EQ(
            ctx,
            faulhaber_sum({CppRat(0), CppRat(0), CppRat(1)}, 1, 1000000),
            CppRat("333333833333500000"));
    });

    // Symbolic scalar algebra, exercised directly rather than through a sum. `sym` builds an
    // expectation from scalar_push, so no row is checked against the operation it is testing.
    {
        using tcalc::consts::ConstId;
        using tcalc::eval::CppRat;
        using tcalc::eval::Scalar;
        const auto sym = [](ConstId id, int exp) {
            Scalar s;
            tcalc::eval::scalar_push(s, static_cast<std::int16_t>(id), exp);
            return s;
        };
        const auto scaled = [](const CppRat &c, Scalar s) {
            s.coeff = c;
            return s;
        };
        const Scalar two = tcalc::eval::scalar_rational(CppRat(2));
        const Scalar pi = sym(ConstId::Pi, 1);
        const Scalar e = sym(ConstId::EulerNumber, 1);

        const std::vector<ScalarCase> scalar_cases = {
            {.id = "a symbol times itself raises its exponent",
             .input = {pi, pi, '*'},
             .expected = sym(ConstId::Pi, 2)},
            {.id = "a symbol over itself is exactly one",
             .input = {pi, pi, '/'},
             .expected = tcalc::eval::scalar_rational(CppRat(1))},
            {.id = "a squared symbol over itself is exactly the symbol",
             .input = {sym(ConstId::Pi, 2), pi, '/'},
             .expected = pi},
            {.id = "like terms add exactly",
             .input = {pi, pi, '+'},
             .expected = scaled(CppRat(2), pi)},
            {.id = "like terms cancel exactly",
             .input = {pi, pi, '-'},
             .expected = scaled(CppRat(0), pi)},
            {.id = "two symbols take two slots",
             .input = {pi, e, '*'},
             .expected =
                 tcalc::eval::scalar_mul(sym(ConstId::Pi, 1), sym(ConstId::EulerNumber, 1))},
            {.id = "a symbol divides back out of a product",
             .input = {tcalc::eval::scalar_mul(pi, e), e, '/'},
             .expected = pi},
        };

        for (const auto &tc : scalar_cases) {
            test_detail::with_case(ctx, std::string("scalar :: ") + tc.id, [&] {
                const auto got = tc.input.op == '*'
                                     ? tcalc::eval::scalar_mul(tc.input.lhs, tc.input.rhs)
                                 : tc.input.op == '/'
                                     ? tcalc::eval::scalar_div(tc.input.lhs, tc.input.rhs)
                                     : tcalc::eval::scalar_add(
                                           tc.input.lhs, tc.input.rhs, tc.input.op == '+' ? 1 : -1);
                EXPECT_EQ(ctx, tcalc::eval::scalar_equal(got, tc.expected), true);
            });
        }

        // Predicates and the opaque fall-back do not fit a two-operand row.
        test_detail::with_case(ctx, "scalar :: predicates and the opaque fall-back", [&] {
            EXPECT_EQ(ctx, tcalc::eval::scalar_is_rational(two), true);
            EXPECT_EQ(ctx, tcalc::eval::scalar_is_rational(pi), false);
            EXPECT_EQ(ctx, tcalc::eval::scalar_is_rational(tcalc::eval::scalar_div(pi, pi)), true);
            EXPECT_EQ(ctx, tcalc::eval::scalar_is_zero(tcalc::eval::scalar_add(pi, pi, -1)), true);
            // Unlike terms leave the symbolic world; the value survives, the identity does not.
            const Scalar sum = tcalc::eval::scalar_add(two, pi, 1);
            EXPECT_EQ(ctx, tcalc::eval::scalar_is_rational(sum), false);
            EXPECT_EQ(ctx, tcalc::eval::scalar_equal(sum, pi), false);
            const double want = 2.0 + std::get<double>(tcalc::eval::scalar_eval(pi));
            EXPECT_EQ(ctx, tcalc::eval::scalar_eval(sum) == tcalc::Value{want}, true);
        });
    }

    // The same walk the closed forms use, with no bound variable, so every token folds into the
    // var-free arm and the result is the span's Scalar. This is what lets the radian trig path
    // see that an argument was a rational multiple of pi after the Value has lost it.
    test_detail::with_case(ctx, "scalar_of_tokens :: reads a var-free span", [&] {
        using tcalc::eval::CppRat;
        const auto of = [&](const char *src) {
            return tcalc::eval::scalar_of_tokens(
                tcalc::eval::shunting_yard(tcalc::parser::tokenize(src).tokens));
        };
        const auto pi_coeff = [&](const char *src) -> std::optional<CppRat> {
            const auto s = of(src);
            if (!s || s->n_syms != 1 || s->real || s->syms[0].exp != 1)
                return std::nullopt;
            if (s->syms[0].id != tcalc::eval::const_sym(tcalc::consts::ConstId::Pi))
                return std::nullopt;
            return s->coeff;
        };
        EXPECT_EQ(ctx, pi_coeff("π").has_value(), true);
        EXPECT_EQ(ctx, *pi_coeff("π"), CppRat(1));
        EXPECT_EQ(ctx, *pi_coeff("2π"), CppRat(2));
        EXPECT_EQ(ctx, *pi_coeff("π/6"), CppRat(1, 6));
        EXPECT_EQ(ctx, *pi_coeff("\\frac{π}{6}"), CppRat(1, 6));
        EXPECT_EQ(ctx, *pi_coeff("3π/2"), CppRat(3, 2));
        // A plain rational is still a Scalar, just not a pi-carrying one.
        EXPECT_EQ(ctx, pi_coeff("30").has_value(), false);
        EXPECT_EQ(ctx, of("30")->coeff, CppRat(30));
        // pi squared is not a rational multiple of a half turn.
        EXPECT_EQ(ctx, pi_coeff("π^{2}").has_value(), false);
    });

    // A Scalar as t half turns. In radians only a rational multiple of pi qualifies, since a
    // rational number of radians is an irrational number of half turns; in degrees and grads
    // only a plain rational does.
    test_detail::with_case(ctx, "scalar_half_turns :: reads a scalar per unit", [&] {
        using tcalc::eval::scalar_half_turns;
        using tcalc::eval::scalar_rational;
        using tcalc::eval::scalar_symbol;
        using tcalc::eval::CppRat;
        const auto rad = Calculator::AngleUnit::RAD;
        const auto deg = Calculator::AngleUnit::DEG;
        const auto grad = Calculator::AngleUnit::GRAD;
        const auto pi = scalar_symbol(tcalc::consts::ConstId::Pi);
        auto pi_times = [&](int num, int den) {
            auto s = pi;
            s.coeff = CppRat(num, den);
            return s;
        };
        EXPECT_EQ(ctx, *scalar_half_turns(pi, c, rad), CppRat(1));
        EXPECT_EQ(ctx, *scalar_half_turns(pi_times(1, 6), c, rad), CppRat(1, 6));
        EXPECT_EQ(ctx, *scalar_half_turns(pi_times(-3, 2), c, rad), CppRat(-3, 2));
        // A plain rational is a number of radians, never a rational count of half turns.
        EXPECT_EQ(ctx, scalar_half_turns(scalar_rational(CppRat(1)), c, rad).has_value(), false);
        EXPECT_EQ(ctx, *scalar_half_turns(scalar_rational(CppRat(0)), c, rad), CppRat(0));
        // Degrees and grads want the plain rational and reject the symbol.
        EXPECT_EQ(ctx, *scalar_half_turns(scalar_rational(CppRat(30)), c, deg), CppRat(1, 6));
        EXPECT_EQ(ctx, *scalar_half_turns(scalar_rational(CppRat(180)), c, deg), CppRat(1));
        EXPECT_EQ(ctx, *scalar_half_turns(scalar_rational(CppRat(100)), c, grad), CppRat(1, 2));
        EXPECT_EQ(ctx, scalar_half_turns(pi, c, deg).has_value(), false);
        EXPECT_EQ(ctx, scalar_half_turns(pi, c, grad).has_value(), false);
    });

    test_detail::with_case(ctx, "closed_forms :: exact_rational_root finds exact roots", [&] {
        using tcalc::eval::CppRat;
        using calc_detail::exact_rational_root;
        EXPECT_EQ(ctx, exact_rational_root(CppRat(4), 2).value(), CppRat(2));
        EXPECT_EQ(ctx, exact_rational_root(CppRat(9), 2).value(), CppRat(3));
        EXPECT_EQ(ctx, exact_rational_root(CppRat(8), 3).value(), CppRat(2));
        EXPECT_EQ(ctx, exact_rational_root(CppRat(4, 9), 2).value(), CppRat(2, 3));
        EXPECT_EQ(ctx, exact_rational_root(CppRat(-8), 3).value(), CppRat(-2));
        // q == 1 is the identity
        EXPECT_EQ(ctx, exact_rational_root(CppRat(5, 7), 1).value(), CppRat(5, 7));
        // Larger and composite q, so Newton's convergence loop is exercised past q = 3.
        EXPECT_EQ(ctx, exact_rational_root(CppRat(27), 3).value(), CppRat(3));
        EXPECT_EQ(ctx, exact_rational_root(CppRat(16), 4).value(), CppRat(2));
        EXPECT_EQ(ctx, exact_rational_root(CppRat(1024), 10).value(), CppRat(2));
        EXPECT_EQ(ctx, exact_rational_root(CppRat(8, 27), 3).value(), CppRat(2, 3));
    });

    test_detail::with_case(ctx, "closed_forms :: exact_rational_root declines non-roots", [&] {
        using tcalc::eval::CppRat;
        using calc_detail::exact_rational_root;
        EXPECT_EQ(ctx, exact_rational_root(CppRat(2), 2).has_value(), false);
        EXPECT_EQ(ctx, exact_rational_root(CppRat(3), 3).has_value(), false);
        EXPECT_EQ(ctx, exact_rational_root(CppRat(-4), 2).has_value(), false); // even, negative
        EXPECT_EQ(ctx, exact_rational_root(CppRat(2, 3), 2).has_value(), false);
        // q > log2(n): the only candidate root is 1, declines fast without Newton
        EXPECT_EQ(ctx, exact_rational_root(CppRat(2), 100).has_value(), false);
        // q <= 0 is not a root degree at all; the function declines rather than trusting the
        // caller (G1 never passes one: a CppRat's denominator is always positive).
        EXPECT_EQ(ctx, exact_rational_root(CppRat(4), 0).has_value(), false);
        EXPECT_EQ(ctx, exact_rational_root(CppRat(4), -2).has_value(), false);
    });

    // Relative comparison with an absolute floor, so a reference of 0 still has slack.
    // 1e-9 is what the trig cases already use.
    const auto near_rel = [](double got, double want) {
        return std::abs(got - want) <= 1e-9 * std::max(1.0, std::abs(want));
    };

    test_detail::with_case(
        ctx, "closed form :: a double-bound session variable falls to brute", [&] {
            // A is bound to a double, not a Rational, so classify_walk's exactness gate rejects
            // the coefficient and the body brute-forces: 0.5 * (1 + 2 + 3) = 3.0, a double.
            session_vars().clear();
            session_vars().set("A", Value{0.5});
            EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} An"), Value{3.0});
            session_vars().clear();
        });

    // Each body's true value is astronomically large and cannot be written as a literal, so
    // the assertion is by alternative, not value.
    const std::vector<ArmCase> iterated_closed_arm_cases = {
        // Cap-exempt: 54M is far past kMaxIterations; the closed form is instant. The result
        // overflows int64, so it comes back a BigInt, as the brute force's `+` would.
        {.id = "is cap-exempt",
         .input = "\\sum_{n=1}^{54000000} (n^{2} - 3n)",
         .expected = Arm::BigInt},
        // The geometric closed form is O(log range): a 54M range that a brute loop could never
        // finish inside a test returns instantly, proving the geometric path handled it (not
        // the loop). 2^n overflows int64, and the geometric path uses BigReal (not double)
        // past that.
        {.id = "geometric is O(log range), not a loop",
         .input = "\\sum_{n=1}^{54000000} 2^{n}",
         .expected = Arm::Big},
        // G1's ratio = c^a is built by rat_pow (binary exponentiation), not a loop over the
        // range, so a huge range with a large (but not absurd) slope a still returns
        // instantly: proof the affine exponent closes rather than declining to brute (54M
        // terms brute could never finish).
        {.id = "affine exponent closes over a huge range",
         .input = "\\sum_{n=1}^{54000000} 2^{100n}",
         .expected = Arm::Big},
        // a = 1000000 makes the ratio c^a itself a ~1,000,000-bit number, still inside
        // kMaxRatioBits (8M): constructing it via rat_pow is fast (O(log a) squarings), and it
        // is far past kMaxIntBits, so the geometric sum lands in BigReal, not a
        // Rational. Also the fence on the cap's lower end: this body closes today and must
        // keep closing, so the cap can never be tightened below it.
        {.id = "a large slope still returns a BigReal value",
         .input = "\\sum_{n=1}^{3} 2^{1000000n}",
         .expected = Arm::Big},
        // A whole literal past int64 is an exact coefficient, so the body closes instead of
        // looping (\sum_{n=1}^{10^{8}} (n+1e20) took over 30 s brute).
        {.id = "a whole literal past int64 is an exact coefficient",
         .input = "\\sum_{n=1}^{3} (n+1e20)",
         .expected = Arm::BigInt},
    };

    for (const auto &tc : iterated_closed_arm_cases) {
        test_detail::with_case(ctx, std::string("closed form :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            EXPECT_EQ(ctx, arm_of(eval_text(c, tc.input)), tc.expected);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        });
    }

    // The sum lands in the arm its terms add up to, whichever path computes it.
    const std::vector<ArmCase> iterated_sum_arm_cases = {
        {.id = "a zero double over the variable",
         .input = "\\sum_{n=1}^{3} ln(1)/n",
         .expected = Arm::Double},
        {.id = "a zero double times a power",
         .input = "\\sum_{n=1}^{3} ln(1)*2^{n}",
         .expected = Arm::Double},
        {.id = "a double times powers that add up past int64",
         .input = "\\sum_{n=1}^{400} 1e-15*n^{7}",
         .expected = Arm::Double},
        {.id = "whole powers whose last ratio step passes int64",
         .input = "\\sum_{n=1}^{12} 30^{n}",
         .expected = Arm::Rat},
    };
    for (const auto &tc : iterated_sum_arm_cases) {
        test_detail::with_case(ctx, std::string("sum arm :: ") + tc.id, [&] {
            EXPECT_EQ(ctx, arm_of(eval_text(c, tc.input)), tc.expected);
        });
    }

    // The message text is the contract: it is asserted verbatim, and only after confirming
    // the body actually threw (a bare try/catch with no throw would otherwise let the message
    // assertion silently pass).
    const std::vector<MsgCase> iterated_closed_absurd_slope_cases = {
        // The throw fires from a bit-length estimate before any big computation runs, so
        // tripping it does not need a truly huge exponent: a = 5000000 puts the ratio past
        // kMaxRatioBits (8M, counted as base_bits * |a|), mirroring the var-free product's own
        // cap. Closing this body would mean a multi-minute exact -> BigReal conversion, so an
        // error is the honest answer, not a decline to a brute loop that cannot compute it
        // either.
        {.id = "an absurd slope throws, never declines",
         .input = "\\sum_{n=1}^{3} 2^{5000000n}",
         .expected = "Sum range is too large to compute."},
        // classify_walk serves both \sum and \prod, so the ratio-size cap must name whichever
        // operator called it: a \prod hitting the same cap reports "Product", not "Sum".
        {.id = "a prod's absurd slope throws with the product wording",
         .input = "\\prod_{n=1}^{3} 2^{5000000n}",
         .expected = "Product range is too large to compute."},
        // base_bits <= 1 (root is 1) skips the bit-length check above; the slope's own
        // magnitude, built by exact multiplication of three int64 literals, still throws.
        {.id = "a trivial base under an absurd slope still throws",
         .input = "\\sum_{n=1}^{3} 1^{100000000*100000000*100000000n}",
         .expected = "Sum range is too large to compute."},
    };

    for (const auto &tc : iterated_closed_absurd_slope_cases) {
        test_detail::with_case(ctx, std::string("closed form :: ") + tc.id, [&] {
            EXPECT_THROWS(ctx, eval_text(c, tc.input));
            bool threw = false;
            try {
                eval_text(c, tc.input);
            } catch (const CalculatorError &e) {
                threw = true;
                EXPECT_EQ(ctx, std::string(e.what()), std::string(tc.expected));
            }
            EXPECT_EQ(ctx, threw, true);
        });
    }

    // Product-specific size guards, distinct from the shared ratio-size cap above: three
    // independent checks -- E past int64, count past int64 (both feed a Pow exponent), and the
    // var-free product's kMaxIterations cap -- each proven with the exact range that trips it and
    // no other. All report the same message because the calling site is what differs, not the
    // wording.
    const std::vector<MsgCase> iterated_closed_product_guard_cases = {
        // E is quadratic in the range, so it overflows int64 long before a loop could finish.
        {.id = "geometric product's E overflowing int64 throws, not declines",
         .input = "\\prod_{n=1}^{5000000000} 2^{n}",
         .expected = "Product range is too large to compute."},
        // count is 2^64 here, past the int64 a Pow exponent takes, while E telescopes to near 0;
        // the coefficient is what makes the count matter.
        {.id = "geometric product's count past int64 throws",
         .input = "\\prod_{n=-9223372036854775807-1}^{9223372036854775807} 3*2^{n}",
         .expected = "Product range is too large to compute."},
        // The var-free path raises c^count exactly, and one big-int squaring is a single
        // allocation the deadline cannot interrupt, so it keeps a size bound of its own.
        {.id = "a var-free product over a huge range is still capped",
         .input = "\\prod_{n=1}^{2000000} 3",
         .expected = "Product range is too large to compute."},
        {.id = "a var-free product to a limit past int64 is capped too",
         .input = "\\prod_{n=1}^{10000000000000000000} 1",
         .expected = "Product range is too large to compute."},
        // -...807-1 is exactly INT64_MIN: the count is 2^64.
        {.id = "a var-free product over the whole int64 span is capped",
         .input = "\\prod_{n=-9223372036854775807-1}^{9223372036854775807} 3",
         .expected = "Product range is too large to compute."},
    };

    for (const auto &tc : iterated_closed_product_guard_cases) {
        test_detail::with_case(ctx, std::string("closed form :: ") + tc.id, [&] {
            EXPECT_THROWS(ctx, eval_text(c, tc.input));
            bool threw = false;
            try {
                eval_text(c, tc.input);
            } catch (const CalculatorError &e) {
                threw = true;
                EXPECT_EQ(ctx, std::string(e.what()), std::string(tc.expected));
            }
            EXPECT_EQ(ctx, threw, true);
        });
    }

    // Twelve sums around one loop: a second evaluation at each level would run the loop 2^{12}
    // times.
    std::string nested_roots = "\\sum_{m=1}^{1100} ln(m)";
    std::string nested_tans = nested_roots;
    std::string nested_angles = nested_roots;
    std::string nested_parens = nested_roots;
    for (const char v : std::string("abdflnopqrtu")) {
        const std::string sum = std::string("\\sum_{") + v + "=1}^{1} ";
        nested_roots = sum + "(" + nested_roots + ")^{1/2}";
        nested_tans = sum + "(" + v + "*(" + nested_tans + ")+tan(" + v + "))";
        nested_angles = sum + "sin((2+" + nested_angles + ")^{1/2}*" + v + ")";
        nested_parens = sum + "(" + v + "*(√(" + nested_parens + "))+tan(" + v + "))";
    }

    // Budget-gated proofs that a body closes instead of falling to brute: a huge range under a
    // 20 ms budget would blow straight through it if brute ran, so a returned value proves the
    // closed form short-circuited before the loop ever started (not a bare 54M call, so a
    // regression fails fast instead of hanging the suite). The shared wrapper -- set the
    // budget, run inside a try/catch, restore the budget even if the body throws, then assert
    // no throw fired -- is the whole point of this table. Both rows here are asserted by
    // alternative (sharing the Arm representation above) because the true result is
    // astronomically large and cannot be written as a literal; the G4 zero-coefficient proof
    // below is not, since its whole point is a specific value, so it keeps its own
    // `with_case` rather than being forced into this table.
    const std::vector<ArmCase> iterated_closed_budget_cases = {
        // G2 proof of closing, not brute: pre-G2 a Geo base under a literal power declined and
        // the brute loop hit the budget; G2 folds (2^n)^2 into one Geo term via ct_mul before
        // the loop ever starts, so it returns well inside the budget.
        {.id = "G2 closes a geo base under a literal power, not a loop",
         .input = "\\sum_{n=1}^{54000000} (2^{n})^{2}",
         .expected = Arm::Big},
        // Fix round 1 proof: a negative literal power on a Geo base closes too (the widened
        // guard), not just a positive one. Pre-fix this declines (Geo base + negative
        // exponent) and the brute loop over 54M terms hits the budget; post-fix ct_div inverts
        // the positive-power Geo term before the loop ever starts.
        {.id = "G2 closes a negative literal power on a geo base, not a loop",
         .input = "\\sum_{n=1}^{54000000} (2^{n})^{-1}",
         .expected = Arm::Big},
        {.id = "a constant under a power is evaluated once",
         .input = nested_roots.c_str(),
         .expected = Arm::Double},
        {.id = "a constant beside a part with no closed form is evaluated once",
         .input = nested_tans.c_str(),
         .expected = Arm::Double},
        {.id = "a constant alone in a bracket is evaluated once",
         .input = nested_parens.c_str(),
         .expected = Arm::Double},
        {.id = "a constant under a power in an angle is evaluated once",
         .input = nested_angles.c_str(),
         .expected = Arm::Double},
        {.id = "a zero double over the variable, past the budget",
         .input = "\\sum_{n=1}^{100000000} ln(1)/n",
         .expected = Arm::Double},
        {.id = "a quotient under its divisor's root",
         .input = "\\sum_{n=-100000000}^{-1} sin((n^{2}+n)/n)",
         .expected = Arm::Double},
        {.id = "a double ratio of one beside a power of e",
         .input = "\\sum_{n=1}^{1000000000} (2*5e-1)^{n}*e^{-n}",
         .expected = Arm::Big},
        {.id = "a divisor's zeros over a huge range",
         .input = "\\sum_{n=-10^{1000}}^{10^{1000}} sin((2*n-3)^{8}/(2*n-3)^{8})",
         .expected = Arm::Big},
    };

    for (const auto &tc : iterated_closed_budget_cases) {
        test_detail::with_case(ctx, std::string("closed form :: ") + tc.id, [&] {
            tcalc::eval::set_eval_time_budget_ms(20);
            bool threw = false;
            std::optional<Value> v;
            try {
                v = eval_text(c, tc.input);
            } catch (const CalculatorError &) {
                threw = true;
            }
            tcalc::eval::set_eval_time_budget_ms(0); // restore the unlimited default
            EXPECT_EQ(ctx, threw, false);
            EXPECT_EQ(ctx, v.has_value() && arm_of(*v) == tc.expected, true);
        });
    }

    // G4 proof: 0*2^n folds ct_geo(0, 2) to Const(0), not a Geo term, so it now composes into
    // the var-free Prod arm (which only accepts Const) and closes over a huge range instead of
    // declining to brute. Budget-gated for the same reason as the two proofs above, but kept
    // out of that table: unlike those, the point here is a specific value (zero), not merely
    // an alternative, so the assertion stays an exact Value comparison.
    test_detail::with_case(
        ctx, "closed form :: G4 zero-coefficient geo term composes into the Prod arm", [&] {
            tcalc::eval::set_eval_time_budget_ms(20);
            bool threw = false;
            std::optional<Value> v;
            try {
                v = eval_text(c, "\\prod_{n=1}^{999999} 0*2^{n}");
            } catch (const CalculatorError &) {
                threw = true;
            }
            tcalc::eval::set_eval_time_budget_ms(0); // restore the unlimited default
            EXPECT_EQ(ctx, threw, false);
            EXPECT_EQ(ctx, v.has_value() && *v == Value{Rational(0)}, true);
        });

    // G1 declines when the coefficient's root is irrational, even though the ratio side would
    // have been exact (2^{n+1/2} = sqrt(2) * 2^n): the whole term is declined, not approximated,
    // so brute runs unchanged and closed-forms-enabled must match closed-forms-disabled exactly.
    test_detail::with_case(ctx, "closed form :: G1 declines an irrational coefficient", [&] {
        constexpr double eps = 1e-9;
        const char *bodies[] = {
            "\\sum_{n=1}^{4} 2^{n/2}",   // ratio itself irrational (sqrt(2))
            "\\sum_{n=1}^{4} 2^{n+1/2}", // ratio exact (2), coefficient sqrt(2) irrational
        };
        for (const char *body : bodies) {
            tcalc::eval::set_closed_forms_enabled(false);
            const Value brute = eval_text(c, body);
            tcalc::eval::set_closed_forms_enabled(true);
            const Value closed = eval_text(c, body);
            EXPECT_EQ(ctx, std::holds_alternative<double>(closed), true);
            EXPECT_EQ(ctx, std::holds_alternative<double>(brute), true);
            EXPECT_EQ(
                ctx, std::abs(std::get<double>(closed) - std::get<double>(brute)) < eps, true);
        }
    });

    // (-4)^{n/2} has no real even root at odd n; G1 declines via exact_rational_root's own
    // negative-even-root guard, and brute promotes those terms to their principal complex
    // root: 2i - 4 - 8i.
    test_detail::with_case(
        ctx, "closed form :: G1 declines a negative base under a fractional exponent", [&] {
            tcalc::eval::set_closed_forms_enabled(true);
            const Value v = eval_text(c, "\\sum_{n=1}^{3} (-4)^{n/2}");
            EXPECT_EQ(ctx, std::holds_alternative<Complex>(v), true);
            EXPECT_EQ(ctx, std::abs(std::get<Complex>(v) - Complex(-4.0, -6.0)) < 1e-14, true);
        });

    // The fence holding Task 3 (G1, affine exponent) and Task 4 (G2, geo base under a literal
    // power) together: three different spellings of 4^n must all fold to the same value. All
    // three land on the same Rational, not just "closed independently".
    test_detail::with_case(ctx, "closed form :: three spellings of 4^n agree", [&] {
        const Value implicit_mul = eval_text(c, "\\sum_{n=1}^{4} 2^{n}2^{n}");
        const Value affine_exp = eval_text(c, "\\sum_{n=1}^{4} 2^{2n}");
        const Value geo_pow = eval_text(c, "\\sum_{n=1}^{4} (2^{n})^{2}");
        EXPECT_EQ(ctx, implicit_mul, Value{Rational(340)});
        EXPECT_EQ(ctx, affine_exp, Value{Rational(340)});
        EXPECT_EQ(ctx, geo_pow, Value{Rational(340)});
    });

    // G2, negative literal power: (2^n)^-1 is the reciprocal term (1/2)^n. Anchored to the same
    // known value both ways, not to a bare "it closed".
    test_detail::with_case(
        ctx, "closed form :: negative literal power on a geo base reciprocates", [&] {
            const Value geo_pow = eval_text(c, "\\sum_{n=1}^{5} (2^{n})^{-1}");
            const Value direct = eval_text(c, "\\sum_{n=1}^{5} (1/2)^{n}");
            EXPECT_EQ(ctx, geo_pow, Value{Rational(31, 32)});
            EXPECT_EQ(ctx, direct, Value{Rational(31, 32)});
        });

    // G3's headline case: (2^n - 2^n) is a like-term subtraction to zero. ct_add routes the
    // result through ct_geo, which folds a zero coefficient to Const(0) (Task 4), so this closes
    // to exactly Rational(0) via Faulhaber's O(1) formula -- not the Geo branch (which would
    // promote a huge range to BigReal) and not a brute loop (a 54,000,000-term range building
    // 2^n each step would never finish inside a test).
    test_detail::with_case(
        ctx, "closed form :: G3 folds 2^n - 2^n to exactly 0, closes not loops", [&] {
            const Value small = eval_text(c, "\\sum_{n=1}^{4} (2^{n}-2^{n})");
            EXPECT_EQ(ctx, small, Value{Rational(0)});
            // Budget-gated like the other G-proofs above: a 54,000,000-term range building 2^n
            // each step would blow well past 20ms if this fell to the brute loop, so a fast,
            // non-throwing, exactly-zero result proves the like-term fold ran, not a loop.
            tcalc::eval::set_eval_time_budget_ms(20);
            bool threw = false;
            std::optional<Value> huge;
            try {
                huge = eval_text(c, "\\sum_{n=1}^{54000000} (2^{n}-2^{n})");
            } catch (const CalculatorError &) {
                threw = true;
            }
            tcalc::eval::set_eval_time_budget_ms(0); // restore the unlimited default
            EXPECT_EQ(ctx, threw, false);
            EXPECT_EQ(ctx, huge.has_value() && *huge == Value{Rational(0)}, true);
            EXPECT_EQ(ctx, huge.has_value() && std::holds_alternative<Rational>(*huge), true);
        });

    // G3 declines a trig like term: sin(n)+sin(n) would need a structural equality on the
    // two argument polynomials, which ct_add does not do. It still brute-forces to the correct
    // value.
    test_detail::with_case(
        ctx, "closed form :: G3 declines a trig like term, brute-forces correctly", [&] {
            const char *body = "\\sum_{n=1}^{5} (sin(n)+sin(n))";
            tcalc::eval::set_closed_forms_enabled(false);
            const Value brute = eval_text(c, body);
            tcalc::eval::set_closed_forms_enabled(true);
            const Value closed = eval_text(c, body);
            EXPECT_EQ(ctx, std::holds_alternative<double>(closed), true);
            EXPECT_EQ(ctx, std::holds_alternative<double>(brute), true);
            EXPECT_EQ(ctx, std::get<double>(closed), std::get<double>(brute));
        });

    // Trig*trig, trig*poly, trig*geo have no closed form yet (separate roadmap items);
    // pin today's decline-to-brute, not a future closed form.
    const std::vector<UnitEvalCase> trig_combination_decline_cases = {
        {.id = "ct_mul trig*trig: sin(n)cos(n)",
         .input = {"\\sum_{n=1}^{5} sin(n)cos(n)", kRad},
         .expected = Value{0.15920828452641983}},
        {.id = "ct_mul trig*poly: n sin(n)",
         .input = {"\\sum_{n=1}^{5} n sin(n)", kRad},
         .expected = Value{-4.738405491908544}},
        {.id = "ct_mul trig*geo: sin(n) 2^n",
         .input = {"\\sum_{n=1}^{5} sin(n) 2^{n}", kRad},
         .expected = Value{-36.34532497274982}},
        {.id = "ct_div X/trig: 1/sin(n)",
         .input = {"\\sum_{n=1}^{5} 1/sin(n)", kRad},
         .expected = Value{7.010128750227617}},
    };
    for (const auto &tc : trig_combination_decline_cases) {
        test_detail::with_case(ctx, std::string("trig combination declines :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            const Value v = eval_text(c, tc.input.src, tc.input.unit);
            EXPECT_EQ(ctx, near_rel(std::get<double>(v), std::get<double>(tc.expected)), true);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), false);
        });
    }

    // Trig sums close: differential closed-vs-brute (float, tolerance), plus an O(1) path proof
    // over a range no brute loop could finish, proving the closed path (not the loop) ran.
    test_detail::with_case(ctx, "closed form :: trig single term (radians)", [&] {
        constexpr double eps = 1e-9;
        const char *bodies[] = {
            "\\sum_{n=1}^{50} sin(n)",
            "\\sum_{n=1}^{50} cos(n)",
            "\\sum_{n=1}^{50} sin(2n)",
            "\\sum_{n=1}^{40} cos(3n)",
            "\\sum_{n=1}^{60} sin(n/2)",
            "\\sum_{n=1}^{50} 3sin(n)",
            "\\sum_{n=1}^{40} -cos(4n)",
            "\\sum_{n=1}^{50} sin(n+1)",
            "\\sum_{n=1}^{40} cos(2n+1)",
            "\\sum_{n=7}^{30} sin(n)",
            "\\sum_{n=0}^{25} cos(n)",
            "\\sum_{n=1}^{40} 2sin(3n+1)"};
        for (const char *body : bodies) {
            tcalc::eval::set_closed_forms_enabled(false);
            const Value brute = eval_text(c, body);
            tcalc::eval::set_closed_forms_enabled(true);
            const Value closed = eval_text(c, body);
            EXPECT_EQ(ctx, std::holds_alternative<double>(closed), true);
            EXPECT_EQ(ctx, std::holds_alternative<double>(brute), true);
            EXPECT_EQ(
                ctx, std::abs(std::get<double>(closed) - std::get<double>(brute)) < eps, true);
        }
        // Path proof: 54M terms return instantly and stay within the Dirichlet bound (~2.09).
        const Value big = eval_text(c, "\\sum_{n=1}^{54000000} sin(n)");
        EXPECT_EQ(ctx, std::holds_alternative<double>(big), true);
        EXPECT_EQ(ctx, std::abs(std::get<double>(big)) < 3.0, true);
    });

    // A pi-based argument that is not periodic still closes. A rational multiple of pi is periodic
    // and closes exactly (Rational); a constant-argument body ("sin(2)" below) is a zero slope,
    // count * trig(phi).
    test_detail::with_case(ctx, "closed form :: trig with π and constant bodies", [&] {
        constexpr double eps = 1e-9;
        const auto near = [&](const char *body, double want) {
            const Value v = eval_text(c, body);
            return std::holds_alternative<double>(v) && std::abs(std::get<double>(v) - want) < eps;
        };
        // Periodic route (this task): exact through the Rational arm, not `near`.
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{10} sin(π n)"), Value{Rational(0)});
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{5} cos(π n)"), Value{Rational(-1)});
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{6} cos(π n)"), Value{Rational(0)});
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{4} sin(π n/2)"), Value{Rational(0)});
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{2} sin(π n/2)"), Value{Rational(1)});
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{4} cos(π n/2)"), Value{Rational(0)});
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{3} cos(π n/2)"), Value{Rational(-1)});
        const auto val = [&](const char *bd) { return std::get<double>(eval_text(c, bd)); };
        EXPECT_EQ(
            ctx,
            std::abs(val("\\sum_{n=1}^{20} sin(n + pi/2)") - val("\\sum_{n=1}^{20} cos(n)")) < eps,
            true);
        EXPECT_EQ(
            ctx,
            std::abs(val("\\sum_{n=1}^{20} cos(n + pi)") + val("\\sum_{n=1}^{20} cos(n)")) < eps,
            true);
        // A π frequency that is a full turn (2 pi) is periodic and closes exactly, O(1).
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{1000000000} sin(2π n)"), Value{Rational(0)});
        EXPECT_EQ(ctx, near("\\sum_{n=1}^{1000000000} sin(2)", 1e9 * std::sin(2.0)), true);
        // extreme bounds: the count, 2^63 + 1, is a BigInt, and the sum a double as its terms are
        const Value big_count = eval_text(c, "\\sum_{n=-1}^{9223372036854775807} sin(2)");
        EXPECT_EQ(ctx, std::holds_alternative<double>(big_count), true);
        EXPECT_EQ(ctx, std::get<double>(big_count) > 0, true);
    });

    // The closed form must agree with brute in every angle unit, since the argument's radian
    // conversion is the calc's own (sin(n) means sin of n degrees in DEG).
    test_detail::with_case(ctx, "closed form :: trig honours the angle unit", [&] {
        constexpr double eps = 1e-9;
        const char *bodies[] = {"\\sum_{n=1}^{40} sin(n)", "\\sum_{n=1}^{40} cos(2n+1)"};
        for (auto unit : {Calculator::AngleUnit::DEG, Calculator::AngleUnit::GRAD}) {
            for (const char *body : bodies) {
                tcalc::eval::set_closed_forms_enabled(false);
                const double brute = std::get<double>(eval_text(c, body, unit));
                tcalc::eval::set_closed_forms_enabled(true);
                const double closed = std::get<double>(eval_text(c, body, unit));
                EXPECT_EQ(ctx, std::abs(closed - brute) < eps, true);
            }
        }
    });

    // A trig argument whose degree >= 1 coefficients are rational multiples of a half turn makes
    // the summand periodic, so one period is summed exactly instead of through the
    // Dirichlet form in double. Ranges are chosen to cover both a whole number of periods and a
    // tail.
    const std::vector<UnitEvalCase> periodic_trig_cases = {
        {.id = "sin pi n",
         .input = {"\\sum_{n=1}^{10} sin(π n)", kRad},
         .expected = Value{Rational(0)}},
        {.id = "sin pi n, odd count",
         .input = {"\\sum_{n=1}^{7} sin(π n)", kRad},
         .expected = Value{Rational(0)}},
        {.id = "sin 2pi n",
         .input = {"\\sum_{n=1}^{10} sin(2π n)", kRad},
         .expected = Value{Rational(0)}},
        {.id = "cos pi n, even count",
         .input = {"\\sum_{n=1}^{4} cos(π n)", kRad},
         .expected = Value{Rational(0)}},
        {.id = "cos pi n, odd count",
         .input = {"\\sum_{n=1}^{5} cos(π n)", kRad},
         .expected = Value{Rational(-1)}},
        {.id = "sin pi n over 2",
         .input = {"\\sum_{n=1}^{4} sin(π n/2)", kRad},
         .expected = Value{Rational(0)}},
        {.id = "sin pi n over 2, tail",
         .input = {"\\sum_{n=1}^{2} sin(π n/2)", kRad},
         .expected = Value{Rational(1)}},
        {.id = "cos pi n over 2",
         .input = {"\\sum_{n=1}^{3} cos(π n/2)", kRad},
         .expected = Value{Rational(-1)}},
        {.id = "quadratic",
         .input = {"\\sum_{n=1}^{10} sin(π n^{2})", kRad},
         .expected = Value{Rational(0)}},
        {.id = "quadratic, 2pi",
         .input = {"\\sum_{n=1}^{10} sin(2π n^{2})", kRad},
         .expected = Value{Rational(0)}},
        {.id = "cubic",
         .input = {"\\sum_{n=1}^{10} sin(π n^{3})", kRad},
         .expected = Value{Rational(0)}},
        {.id = "scaled",
         .input = {"\\sum_{n=1}^{10} 3sin(π n)", kRad},
         .expected = Value{Rational(0)}},
        {.id = "degrees",
         .input = {"\\sum_{n=1}^{10} sin(180 n)", kDeg},
         .expected = Value{Rational(0)}},
        {.id = "degrees, quarter",
         .input = {"\\sum_{n=1}^{4} sin(90 n)", kDeg},
         .expected = Value{Rational(0)}},
        {.id = "degrees, quadratic",
         .input = {"\\sum_{n=1}^{10} sin(180 n^{2})", kDeg},
         .expected = Value{Rational(0)}},
        {.id = "grads",
         .input = {"\\sum_{n=1}^{10} sin(200 n)", kGrad},
         .expected = Value{Rational(0)}},
        // Every row above is Rational(0): each individual term is 0 by Niven's theorem, so a
        // wrong period, wrong reduction or a dropped coefficient still sums to 0 and the row
        // cannot fail. These four have a nonzero expected value so the arithmetic is load-bearing.
        {.id = "scaled, nonzero",
         .input = {"\\sum_{n=1}^{2} 3sin(π n/2)", kRad},
         .expected = Value{Rational(3)}},
        {.id = "quadratic, nonzero",
         .input = {"\\sum_{n=1}^{4} cos(π n^{2}/2)", kRad},
         .expected = Value{Rational(2)}},
        {.id = "crosses zero",
         .input = {"\\sum_{n=-1}^{1} cos(π n/2)", kRad},
         .expected = Value{Rational(1)}},
        {.id = "starts below zero",
         .input = {"\\sum_{n=-3}^{-1} cos(π n/2)", kRad},
         .expected = Value{Rational(-1)}},
        // Expected 0 but not vacuous like the first group: no term here is 0, and the ones the
        // table cannot answer (sqrt(3)/2, sqrt(2)/2) are what cancel. Folding each on sight makes
        // these a double near 0 instead, so the arm alone separates fixed from broken.
        {.id = "irrational terms cancel, degrees",
         .input = {"\\sum_{n=1}^{12} sin(30 n)", kDeg},
         .expected = Value{Rational(0)}},
        {.id = "irrational terms cancel, grads",
         .input = {"\\sum_{n=1}^{8} cos(50 n)", kGrad},
         .expected = Value{Rational(0)}},
        {.id = "irrational terms cancel, radians",
         .input = {"\\sum_{n=1}^{6} sin(π n/3)", kRad},
         .expected = Value{Rational(0)}},
        // a = 1e15 is divisible by 4 (2^15 | a), so residues start at 0; cos(π n^2/2) is period 4
        // with values 1,0,1,0 (sum 2/period). 1e8 whole periods + a 2-term tail (1,0): 2e8+1.
        {.id = "huge lower bound, many whole periods",
         .input = {"\\sum_{n=1000000000000000}^{1000000400000001} cos(π n^{2}/2)", kRad},
         .expected = Value{Rational(200000001)}},
        {.id = "a slope of whole turns past int64",
         .input = {"\\sum_{n=1}^{36000000} sin(360*2^{64}*n+30)", kDeg},
         .expected = Value{Rational(18000000)}},
        // The slope alone would sum to 0 over a period; beside a square it does not.
        {.id = "a square beside a slope",
         .input = {"\\sum_{n=1}^{8} cos(π n^{2}/2+π n)", kRad},
         .expected = Value{Rational(4)}},
        // Sevenths of a turn have no opposites to pair up, yet a whole period sums to 0 (#362).
        {.id = "a period without opposite terms",
         .input = {"\\sum_{n=1}^{14000000000000} cos(2π n/7)", kRad},
         .expected = Value{Rational(0)}},
        {.id = "a period without opposite terms, a phase",
         .input = {"\\sum_{n=1}^{22000000000000} sin(2π n/11+π/7)", kRad},
         .expected = Value{Rational(0)}},
    };
    for (const auto &tc : periodic_trig_cases) {
        test_detail::with_case(ctx, std::string("periodic trig :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            EXPECT_EQ(ctx, eval_text(c, tc.input.src, tc.input.unit), tc.expected);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        });
    }

    // Regression: the period sum's rounding residue used to be multiplied by the number of whole
    // periods, so the error grew with the range rather than staying put. sin of 30n degrees has
    // period 12 summing to exactly 0, and 1e8 = 8333333 * 12 + 4 leaves the tail
    // 1/2 + sqrt(3)/2 + 1 + sqrt(3)/2 = 3/2 + sqrt(3). Folding each term on sight left 1.11e-16
    // per period, so 9.25e-10 after the multiply: wrong in the 9th digit. near_rel's 1e-9 is too
    // loose to see that, hence the explicit tolerance here.
    test_detail::with_case(ctx, "periodic trig :: a period residue is not multiplied up", [&] {
        tcalc::eval::reset_closed_form_taken();
        const Value v = eval_text(c, "\\sum_{n=1}^{100000000} sin(30 n)", kDeg);
        EXPECT_EQ(ctx, std::abs(as_double(v) - (1.5 + std::sqrt(3.0))) < 1e-12, true);
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
    });

    // The whole int64 span is 2^64 terms, a BigInt count: the period sums close it, never a count
    // wrapped to 0 (whole = tail = 0). The tail's four terms leave -sqrt(3)/2, a double.
    test_detail::with_case(ctx, "periodic trig :: the whole int64 span closes by its period", [&] {
        tcalc::eval::reset_closed_form_taken();
        const Value v =
            eval_text(c, "\\sum_{n=-9223372036854775807-1}^{9223372036854775807} sin(π n/3)");
        EXPECT_EQ(ctx, arm_of(v), Arm::Double);
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
    });

    // Periodic but the values are irrational, and a phase that is not a rational turn. Both must
    // close and both must agree with the brute loop, which is the contract this route exists for.
    // The rows carry no expected value, so the alias mirrors RejectCase's monostate.
    const std::vector<UnitBruteCase> periodic_vs_brute_cases = {
        {.id = "thirds", .input = {"\\sum_{n=1}^{12} sin(π n/3)", kRad}, .expected = {}},
        {.id = "phase not a turn",
         .input = {"\\sum_{n=1}^{10} sin(π n + 1)", kRad},
         .expected = {}},
        {.id = "quarter turns", .input = {"\\sum_{n=1}^{9} cos(π n/4)", kRad}, .expected = {}},
        // Regression: an inexact phase (π, e) is in the caller's angle unit, not radians;
        // periodic_term must combine it consistently with the exact reduced part instead of
        // always treating it as radians.
        {.id = "irrational phase, deg",
         .input = {"\\sum_{n=1}^{5} sin(n + π)", kDeg},
         .expected = {}},
        {.id = "irrational phase, deg scaled",
         .input = {"\\sum_{n=1}^{5} sin(30 n + π)", kDeg},
         .expected = {}},
        {.id = "irrational phase, deg cos with e",
         .input = {"\\sum_{n=1}^{5} cos(90 n + e)", kDeg},
         .expected = {}},
        {.id = "irrational phase, grad",
         .input = {"\\sum_{n=1}^{5} sin(n + π)", kGrad},
         .expected = {}},
    };
    for (const auto &tc : periodic_vs_brute_cases) {
        test_detail::with_case(ctx, std::string("periodic trig vs brute :: ") + tc.id, [&] {
            tcalc::eval::set_closed_forms_enabled(false);
            const Value brute = eval_text(c, tc.input.src, tc.input.unit);
            tcalc::eval::set_closed_forms_enabled(true);
            tcalc::eval::reset_closed_form_taken();
            const Value closed = eval_text(c, tc.input.src, tc.input.unit);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
            EXPECT_TRUE(ctx, approx(as_double(closed), as_double(brute), 1e-12));
        });
    }

    // Regression: period 4, count 2 (whole == 0), b == INT64_MAX. The period loop now always
    // starts at 0 (never a + i), so this no longer has an overflow to guard; kept as a value
    // check on the same hard shape. Not compared against brute: last == INT64_MAX makes the
    // brute loop's own `++m` overflow past INT64_MAX too, a separate, pre-existing bug outside
    // this fix. Expected value derived exactly, not from the reduced-mod-period doubles above
    // (those are float noise from pi*n at this magnitude, irrelevant to the exact CppRat
    // reduction the implementation actually does): n mod 4 is 2 then 3, so the terms are
    // sin(pi) = 0 and sin(3pi/2) = -1, summing to -1.
    test_detail::with_case(ctx, "periodic trig :: short tail ending at INT64_MAX", [&] {
        tcalc::eval::reset_closed_form_taken();
        const Value v =
            eval_text(c, "\\sum_{n=9223372036854775806}^{9223372036854775807} sin(π n/2)");
        EXPECT_EQ(ctx, v, Value{Rational(-1)});
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
    });

    // periodic_trig_sum declines and the Dirichlet route answers instead, either because the
    // argument isn't periodic over the integers or because its period exceeds the cap.
    const std::vector<UnitArmCase> trig_declines_cases = {
        {.id = "plain n", .input = {"\\sum_{n=1}^{50} sin(n)", kRad}, .expected = Arm::Double},
        {.id = "half n", .input = {"\\sum_{n=1}^{60} sin(n/2)", kRad}, .expected = Arm::Double},
        {.id = "affine", .input = {"\\sum_{n=1}^{40} cos(2n+1)", kRad}, .expected = Arm::Double},
        {.id = "n over pi", .input = {"\\sum_{n=1}^{20} sin(n/π)", kRad}, .expected = Arm::Double},
        // 9973 is prime, so its denominator q = 9973 exceeds kMaxPeriod/2 (2048): periodic, but
        // past the cap.
        {.id = "period past the cap",
         .input = {"\\sum_{n=1}^{20} sin(π n/9973)", kRad},
         .expected = Arm::Double},
        // 2049 passes the per-step cap (q/g=1 <= kMaxPeriod/2049=1) but fails the tighter final
        // check (q=2049 > kMaxPeriod/2=2048): a period the per-coefficient loop alone would admit.
        {.id = "period between the per-step and final cap",
         .input = {"\\sum_{n=1}^{20} sin(π n/2049)", kRad},
         .expected = Arm::Double},
        // The phase's denominator (2^63-1, an int64-valid fraction on its own) is not bounded by
        // the period cap, which only sees the turns; combined with the n term it overflows int64
        // at n=1, so periodic_term declines and the sum falls to trig_sum instead.
        {.id = "phase denominator overflows int64 once combined",
         .input = {"\\sum_{n=1}^{2} sin(π n + π/9223372036854775807)", kRad},
         .expected = Arm::Double},
        // Same overflow, but count=1 < period=2 makes whole==0: the period loop above is skipped
        // entirely, so it is the tail loop's own guard, not the period loop's, that catches n=1.
        {.id = "phase denominator overflows int64, caught by the tail loop alone",
         .input = {"\\sum_{n=1}^{1} sin(π n + π/9223372036854775807)", kRad},
         .expected = Arm::Double},
    };
    for (const auto &tc : trig_declines_cases) {
        test_detail::with_case(ctx, std::string("trig declines :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            EXPECT_EQ(ctx, arm_of(eval_text(c, tc.input.src, tc.input.unit)), tc.expected);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        });
    }

    // An argument that is not a polynomial (a Root) or that classifies as Geo/Trig itself declines
    // the whole body, so the sum falls fully to brute, and so does a polynomial past first degree
    // that is not periodic.
    const std::vector<UnitEvalCase> periodic_arg_unclassifiable_cases = {
        {.id = "argument is not a polynomial (Root)",
         .input = {"\\sum_{n=1}^{5} sin(sqrt(n))", kRad},
         .expected = Value{4.512310134163881}},
        {.id = "argument classifies as Geo, not Poly",
         .input = {"\\sum_{n=1}^{5} sin(2^{n})", kRad},
         .expected = Value{1.4053765427177605}},
        {.id = "argument has a variable divisor (1/n)",
         .input = {"\\sum_{n=1}^{5} sin(1/n)", kRad},
         .expected = Value{2.0941645102578357}},
        {.id = "argument is of second degree",
         .input = {"\\sum_{n=1}^{5} sin(n^{2})", kRad},
         .expected = Value{0.076531907978886501}},
    };
    for (const auto &tc : periodic_arg_unclassifiable_cases) {
        test_detail::with_case(ctx, std::string("periodic arg declines :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            const Value v = eval_text(c, tc.input.src, tc.input.unit);
            EXPECT_EQ(ctx, near_rel(std::get<double>(v), std::get<double>(tc.expected)), true);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), false);
        });
    }

    // A part without the variable is a constant whatever op it takes, so the body still closes; a
    // part that reads the variable is not one, however straight it looks at n = 0, 1, 2 (#364).
    struct ConstantPartCase {
        std::string id;
        std::string input; // the body of a sum over 1..40
        bool expected;     // whether it has a closed form
        Calculator::AngleUnit unit = kRad;
    };
    const std::vector<ConstantPartCase> constant_part_cases = {
        {.id = "prefix op", .input = "sin(√(2)*n)", .expected = true},
        {.id = "postfix op", .input = "sin(3²*n)", .expected = true},
        {.id = "infix op", .input = "sin((2)⌄(3)*n)", .expected = true},
        {.id = "call", .input = "sin(nCr(5,2)*n)", .expected = true},
        {.id = "call beside a phase", .input = "cos(ln(5)*n+1)", .expected = true},
        {.id = "fractional power", .input = "sin(2^{1/2}*n)", .expected = true},
        {.id = "log with a base", .input = "sin(log_{2}5*n)", .expected = true},
        {.id = "inner sum", .input = "sin(n*\\sum_{m=1}^{3} m)", .expected = true},
        {.id = "constant remainder", .input = "sin(mod(5,3)*n)", .expected = true},
        {.id = "polynomial body", .input = "√(2)*n", .expected = true},
        {.id = "constant sine", .input = "sin(2)*n", .expected = true},
        {.id = "argument that n cancels in", .input = "sin(n-n+3)", .expected = true},
        {.id = "remainder of n", .input = "sin(mod(n,5))", .expected = false},
        {.id = "a call other than sine and cosine", .input = "tan(n)", .expected = false},
        {.id = "degrees", .input = "sin(90*mod(n,3))", .expected = false, .unit = kDeg},
        {.id = "polynomial that n cancels in", .input = "sin(mod(n-n+7,5)*n)", .expected = false},
        {.id = "BigReal constant", .input = "sin(√(10^{20}+1)*n)", .expected = true},
        {.id = "complex constant", .input = "sin(√(-2)*n)", .expected = false},
        {.id = "a complex angle", .input = "sin(√(-2))", .expected = false},
        {.id = "floor of half n", .input = "sin(floor(n/2))", .expected = false},
        {.id = "square root that turns", .input = "sin(√((n-20)²))", .expected = false},
        {.id = "square root of no square", .input = "sin(√(n²+1))", .expected = false},
        {.id = "maximum that turns", .input = "sin(max(n,20))", .expected = false},
        {.id = "gcd that turns", .input = "sin(gcd(n,6))", .expected = false},
        {.id = "sum in n", .input = "sin(\\sum_{m=1}^{3} n*tan(m))", .expected = false},
        {.id = "product in n", .input = "sin(\\prod_{m=1}^{1} (n+m))", .expected = false},
        {.id = "median", .input = "sin(median(n,n+1,n+2))", .expected = false},
        {.id = "standard deviation", .input = "sin(std(n,3*n))", .expected = false},
        {.id = "variance that n cancels in", .input = "sin(var(n,n+2))", .expected = false},
        {.id = "reciprocal of a reciprocal", .input = "sin((n+1)⁻¹⁻¹)", .expected = false},
        {.id = "root times itself", .input = "sin(√(n)*√(n))", .expected = false},
        {.id = "more constants than a scalar's slots",
         .input = "sin(n*π*e*φ*τ*c*h*G*10^{35})",
         .expected = true},
        {.id = "more constants than a scalar's slots, on the left",
         .input = "sin((π*e*φ*τ)*(c*h*G*n)*10^{35})",
         .expected = true},
        {.id = "a constant root", .input = "sin(√(2))", .expected = true},
        {.id = "a root and a number", .input = "sin(√(2)+1)", .expected = true},
        {.id = "a subscripted constant", .input = "sin(b_{W}*n)", .expected = true},
        {.id = "a long literal", .input = "sin(0.1234567890123456789012345*n)", .expected = true},
        {.id = "a root with no degree", .input = "sin(\\root{2}{}*n)", .expected = true},
        {.id = "a quotient with no numerator", .input = "sin(\\frac{}{2}*n)", .expected = true},
        {.id = "a list as an argument", .input = "sin(max([1,2])*n)", .expected = true},
        {.id = "a quotient by a power", .input = "sin(n^{2}/n^{2}*n)", .expected = true},
        {.id = "a divisor zero between two whole numbers",
         .input = "sin((2*n-3)/(2*n-3)*n)",
         .expected = true},
        {.id = "a divisor with a BigReal root",
         .input = "sin((n-√(10^{40}+1))/(n-√(10^{40}+1))*n)",
         .expected = true},
        {.id = "a divisor with no whole root",
         .input = "sin((n^{3}+2*n^{2}-4*n)/(n^{2}+2*n-4))",
         .expected = true},
        {.id = "a quotient over its divisor's root", .input = "sin((n^{2}+n)/n)", .expected = true},
    };
    const auto real = [](const Value &v) {
        if (const auto *b = std::get_if<BigReal>(&v))
            return tcalc::to_double(*b);
        const auto *q = std::get_if<Rational>(&v);
        return q != nullptr ? q->to_double() : std::get<double>(v);
    };
    for (const auto &tc : constant_part_cases) {
        test_detail::with_case(ctx, std::string("constant part :: ") + tc.id, [&] {
            const std::string row = "\\sum_{n=1}^{40} " + tc.input;
            tcalc::eval::set_closed_forms_enabled(false);
            const Value brute = eval_text(c, row.c_str(), tc.unit);
            tcalc::eval::set_closed_forms_enabled(true);
            tcalc::eval::reset_closed_form_taken();
            const Value closed = eval_text(c, row.c_str(), tc.unit);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), tc.expected);
            if (!tc.expected) {
                EXPECT_EQ(ctx, closed == brute, true);
                return;
            }
            EXPECT_EQ(ctx, near_rel(real(closed), real(brute)), true);
            // The loop would take a minute over this range.
            tcalc::eval::set_eval_time_budget_ms(20);
            tcalc::eval::reset_closed_form_taken();
            bool threw = false;
            try {
                eval_text(c, ("\\sum_{n=1}^{100000000} " + std::string(tc.input)).c_str(), tc.unit);
            } catch (const CalculatorError &) {
                threw = true;
            }
            tcalc::eval::set_eval_time_budget_ms(0);
            EXPECT_EQ(ctx, threw, false);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        });
    }

    // Angles the closed form leaves to the loop, which gives its own value or its own error.
    struct AngleDeclineCase {
        std::string id;
        std::string input;
        Calculator::AngleUnit unit = kRad;
    };
    const std::vector<AngleDeclineCase> angle_declines = {
        {.id = "zero over a line that meets zero", .input = "\\sum_{n=1}^{3} sin(ln(1)/(n-2))"},
        {.id = "a line over itself from zero", .input = "\\sum_{n=0}^{3} sin(n/n)"},
        {.id = "a divisor that is no line",
         .input = "\\sum_{n=1}^{3} sin((n^{2}+n-6)/(n^{2}+n-6))"},
        {.id = "a divisor that touches zero", .input = "\\sum_{n=1}^{3} sin((n-2)^{2}/(n-2)^{2})"},
        {.id = "a cubic divisor",
         .input = "\\sum_{n=0}^{9} sin((n^{3}-12*n^{2}+41*n-42)/(n^{3}-12*n^{2}+41*n-42))"},
        {.id = "a zero divisor before an undefined variable",
         .input = "\\sum_{n=1}^{3} sin((n-2)/(n-2)+u)"},
        {.id = "a zero divisor before a part with no term",
         .input = "\\sum_{n=1}^{3} sin((n-2)/(n-2)*tan(n)+u)"},
        {.id = "a divisor with a double slope",
         .input = "\\sum_{n=2}^{3} sin((5e-1*n-1)/(5e-1*n-1))"},
        {.id = "zero over a divisor with a double start",
         .input = "\\sum_{n=2}^{3} sin(0/(n-4*5e-1))"},
        {.id = "a list in an angle", .input = "\\sum_{n=1}^{3} sin([1,2]*n)"},
        {.id = "an undefined variable in an angle", .input = "\\sum_{n=1}^{3} sin(floor(b)+n)"},
        {.id = "an undefined variable as a body", .input = "\\sum_{n=1}^{3} b"},
        {.id = "a log with no value in an angle", .input = "\\sum_{n=1}^{3} sin(n*(log_{2} ))"},
        {.id = "an operator with no operand in an angle", .input = "\\sum_{n=1}^{3} sin(n*)"},
        {.id = "a sum with no body around a sine", .input = "\\sum_{m=1}^{4} sin"},
        {.id = "a sine of two arguments", .input = "\\sum_{n=1}^{3} sin(n,2)"},
    };
    const auto outcome = [&](const AngleDeclineCase &tc) -> std::pair<double, std::string> {
        try {
            return {real(eval_text(c, tc.input.c_str(), tc.unit)), ""};
        } catch (const std::exception &e) {
            return {0.0, e.what()};
        }
    };
    for (const auto &tc : angle_declines) {
        test_detail::with_case(ctx, std::string("angle declines :: ") + tc.id, [&] {
            tcalc::eval::set_closed_forms_enabled(false);
            const auto brute = outcome(tc);
            tcalc::eval::set_closed_forms_enabled(true);
            tcalc::eval::reset_closed_form_taken();
            const auto got = outcome(tc);
            EXPECT_EQ(ctx, got.second, brute.second);
            EXPECT_EQ(ctx, near_rel(got.first, brute.first), true);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), false);
        });
    }

    // The line is on the angle in the unit it is read in.
    test_detail::with_case(ctx, "angle digits :: a slope past BigReal's digits in degrees", [&] {
        EXPECT_THROWS(ctx, eval_text(c, "\\sum_{n=10^{34}}^{10^{34}+2} sin((√2)*n)", kDeg));
    });

    // Same full-decline contract as above, but the result itself is Complex.
    test_detail::with_case(ctx, "periodic arg declines :: argument is Complex (Root of -n)", [&] {
        tcalc::eval::reset_closed_form_taken();
        const Value v = eval_text(c, "\\sum_{n=1}^{5} sin(sqrt(-n))");
        const Complex got = std::get<Complex>(v);
        EXPECT_EQ(ctx, got.real(), 0.0);
        EXPECT_EQ(ctx, near_rel(got.imag(), 14.099580202993721), true);
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), false);
    });

    // kMaxSyms == 6: a trig or geo term times 7 distinct constants overflows the slot on
    // the 7th, in ct_mul or ct_div, and the product goes on by its value.
    const std::vector<UnitEvalCase> symbol_slot_overflow_cases = {
        {.id = "ct_mul trig * 7 constants",
         .input = {"\\sum_{n=1}^{3} sin(n) pi euler phi tau lightspeed planck gravitation", kRad},
         .expected = Value{2.177658817540871e-33}},
        {.id = "ct_mul geo * 7 constants",
         .input = {"\\sum_{n=1}^{3} 2^{n} pi euler phi tau lightspeed planck gravitation", kRad},
         .expected = Value{1.6114704825199063e-32}},
        {.id = "ct_div trig / 7th constant",
         .input = {"\\sum_{n=1}^{3} sin(n) pi euler phi tau lightspeed planck / gravitation", kRad},
         .expected = Value{4.888531194045986e-13}},
        {.id = "ct_div geo / 7th constant",
         .input = {"\\sum_{n=1}^{3} 2^{n} pi euler phi tau lightspeed planck / gravitation", kRad},
         .expected = Value{3.6175197228456783e-12}},
    };
    // near_rel's absolute floor would pass any two values this small; these have no
    // cancellation, so a plain relative check is the honest one here.
    const auto near_tiny = [](double got, double want) {
        return std::abs(got - want) <= 1e-9 * std::abs(want);
    };
    for (const auto &tc : symbol_slot_overflow_cases) {
        test_detail::with_case(ctx, std::string("symbol slot overflow closes :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            const Value v = eval_text(c, tc.input.src, tc.input.unit);
            EXPECT_EQ(ctx, near_tiny(std::get<double>(v), std::get<double>(tc.expected)), true);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        });
    }

    // Bodies that STAY in closed form (sums go through Faulhaber, var-free products through
    // c^count). The value is exact and equals brute force for these int64-range results.
    const std::vector<EvalCase> iterated_closed_cases = {
        {.id = "sum: a zero base past kMaxDegree",
         .input = "\\sum_{n=4}^{6} 0^{25}",
         .expected = Value{Rational(0)}},
        {.id = "sum: a fraction base past kMaxDegree",
         .input = "\\sum_{n=4}^{6} (3/2)^{25}",
         .expected = Value{Rational(2541865828329, 33554432)}},
        {.id = "pi times a root in an angle",
         .input = "\\sum_{n=1}^{40} sin(π*√(4)*n)",
         .expected = Value{Rational(0)}},
        {.id = "pi times a power of e in an angle",
         .input = "\\sum_{n=1}^{40} sin(π*e^{ln(5)}*n)",
         .expected = Value{Rational(0)}},
        {.id = "pi over a root in an angle",
         .input = "\\sum_{n=1}^{40} sin(\\frac{π}{√(4)}*n)",
         .expected = Value{Rational(0)}},
        {.id = "sum of squares, term rule",
         .input = "\\sum_{n=1}^{4} n^{2}",
         .expected = Value{Rational(30)}},
        {.id = "term rule with surrounding terms",
         .input = "2 + \\sum_{n=1}^{5} n^{2} - 4",
         .expected = Value{Rational(53)}},
        {.id = "parenthesised polynomial body",
         .input = "\\sum_{n=1}^{5} (n^{2} - 3n)",
         .expected = Value{Rational(10)}},
        {.id = "power of a binomial base",
         .input = "\\sum_{n=1}^{5} (n+2)^{3}",
         .expected = Value{Rational(775)}},
        {.id = "canonicalises to a lower degree",
         .input = "\\sum_{n=1}^{5} ((n+1)^{2} - n^{2})", // = sum of 2n+1
         .expected = Value{Rational(35)}},
        {.id = "full multi-term polynomial",
         .input = "\\sum_{n=1}^{4} (n^{3} + 2n^{2} - n + 5)",
         .expected = Value{Rational(170)}},
        {.id = "fraction with rational coefficients",
         .input = "\\sum_{n=1}^{6} \\frac{n^{2} - 1}{2}",
         .expected = Value{Rational(85, 2)}},
        {.id = "exact division n^2/n reduces to n",
         .input = "\\sum_{n=1}^{4} n^{2}/n", // = sum of n = 10
         .expected = Value{Rational(10)}},
        {.id = "zero over the variable",
         .input = "\\sum_{n=1}^{4} 0/n",
         .expected = Value{Rational(0)}},
        {.id = "exact division fills the hole (brute would 0/0 at n=1, so a value proves closed)",
         .input = "\\sum_{n=1}^{4} \\frac{n^{3}-1}{n-1}", // = sum of n^2+n+1 = 3+7+13+21
         .expected = Value{Rational(44)}},
        {.id = "product of factors convolved out",
         .input = "\\sum_{n=1}^{5} n(n+1)(n+2)",
         .expected = Value{Rational(420)}},
        {.id = "degree 4 exercises B_4",
         .input = "\\sum_{n=1}^{4} n^{4}",
         .expected = Value{Rational(354)}},
        {.id = "degree 5", .input = "\\sum_{n=1}^{4} n^{5}", .expected = Value{Rational(1300)}},
        {.id = "degree 6 exercises B_6",
         .input = "\\sum_{n=1}^{3} n^{6}",
         .expected = Value{Rational(794)}},
        {.id = "degree 20 stays closed (raised cap)",
         .input = "\\sum_{n=1}^{3} (n+1)^{10}(n-1)^{10}",
         .expected = Value{Rational(1073800873)}},
        {.id = "degree 24 exercises B_24 at the cap",
         .input = "\\sum_{n=1}^{3} (n+1)^{12}(n-1)^{12}",
         .expected = Value{Rational(68720008177)}},
        {.id = "geometric sum 2^n",
         .input = "\\sum_{n=1}^{5} 2^{n}", // 2+4+8+16+32
         .expected = Value{Rational(62)}},
        {.id = "geometric sum 3^n",
         .input = "\\sum_{n=1}^{4} 3^{n}", // 3+9+27+81
         .expected = Value{Rational(120)}},
        {.id = "geometric sum with a fractional ratio",
         .input = "\\sum_{n=1}^{5} (1/2)^{n}", // 1/2+1/4+1/8+1/16+1/32
         .expected = Value{Rational(31, 32)}},
        {.id = "geometric sum with a leading coefficient",
         .input = "\\sum_{n=1}^{4} 3*2^{n}", // 3*(2+4+8+16)
         .expected = Value{Rational(90)}},
        {.id = "geometric sum with a negative ratio",
         .input = "\\sum_{n=1}^{4} (-2)^{n}", // -2+4-8+16
         .expected = Value{Rational(10)}},
        {.id = "geometric sum over a range not starting at 1",
         .input = "\\sum_{n=2}^{4} 2^{n}", // 4+8+16
         .expected = Value{Rational(28)}},
        // G1: an affine exponent a*n + b is still geometric, ratio = c^a, coeff = c^b.
        {.id = "affine exponent, a=2",
         .input = "\\sum_{n=1}^{4} 2^{2n}", // 4+16+64+256
         .expected = Value{Rational(340)}},
        {.id = "affine exponent, a=3",
         .input = "\\sum_{n=1}^{3} 2^{3n}", // 8+64+512
         .expected = Value{Rational(584)}},
        {.id = "affine exponent, b=+1",
         .input = "\\sum_{n=1}^{4} 2^{n+1}", // 4+8+16+32
         .expected = Value{Rational(60)}},
        {.id = "affine exponent, b=-1",
         .input = "\\sum_{n=1}^{4} 2^{n-1}", // 1+2+4+8
         .expected = Value{Rational(15)}},
        {.id = "affine exponent, negated bare variable",
         .input = "\\sum_{n=1}^{4} 2^{-n}", // 1/2+1/4+1/8+1/16
         .expected = Value{Rational(15, 16)}},
        {.id = "affine exponent, a=2 and b=1",
         .input = "\\sum_{n=1}^{3} 2^{2n+1}", // 8+32+128
         .expected = Value{Rational(168)}},
        {.id = "affine exponent, negative integer a on a fractional base",
         .input = "\\sum_{n=1}^{4} (1/2)^{-n}", // 2+4+8+16
         .expected = Value{Rational(30)}},
        {.id = "affine exponent, a=2 on a negative base",
         .input = "\\sum_{n=1}^{3} (-2)^{2n}", // 4+16+64
         .expected = Value{Rational(84)}},
        {.id = "affine exponent, b=+1 on a negative base",
         .input = "\\sum_{n=1}^{4} (-2)^{n+1}", // 4-8+16-32
         .expected = Value{Rational(-20)}},
        {.id = "affine exponent, fractional a=1/2 with an exact root",
         .input = "\\sum_{n=1}^{4} 4^{n/2}", // 2+4+8+16
         .expected = Value{Rational(30)}},
        {.id = "affine exponent, fractional a=1/2, base 9",
         .input = "\\sum_{n=1}^{4} 9^{n/2}", // 3+9+27+81
         .expected = Value{Rational(120)}},
        {.id = "affine exponent, fractional a=1/3, base 8",
         .input = "\\sum_{n=1}^{4} 8^{n/3}", // 2+4+8+16
         .expected = Value{Rational(30)}},
        // (-8)^{n/3} = (-2)^n exactly (odd root of a negative base is fine), so this closes to
        // Rational 2796202. Brute disagrees: its int64 exact path gives up by n=22 and the
        // double retry evaluates std::pow(-8.0, 7.333...), a fractional power of a negative
        // base, landing on nan. The closed answer is the correct one -- do not "fix" it to
        // match brute's nan.
        {.id = "affine exponent, fractional a=1/3 on a negative base: exact where brute NaNs",
         .input = "\\sum_{n=1}^{22} (-8)^{n/3}",
         .expected = Value{Rational(2796202)}},
        {.id = "G1 composes with ct_div",
         .input = "\\sum_{n=1}^{3} \\frac{2^{2n}}{3^{n}}", // (4/3)+(16/9)+(64/27) = 148/27
         .expected = Value{Rational(148, 27)}},
        // G2: a Geo base under a literal integer power, (c r^n)^k = c^k (r^k)^n.
        {.id = "G2 geo base squared: (2^n)^2 = 4^n",
         .input = "\\sum_{n=1}^{4} (2^{n})^{2}", // 4+16+64+256
         .expected = Value{Rational(340)}},
        {.id = "G2 geo base cubed: (2^n)^3 = 8^n",
         .input = "\\sum_{n=1}^{3} (2^{n})^{3}", // 8+64+512
         .expected = Value{Rational(584)}},
        {.id = "G2 geo base to the zeroth power is 1",
         .input = "\\sum_{n=1}^{5} (2^{n})^{0}", // 1+1+1+1+1
         .expected = Value{Rational(5)}},
        {.id = "G2 fractional geo base squared: ((1/2)^n)^2 = (1/4)^n",
         .input = "\\sum_{n=1}^{5} ((1/2)^{n})^{2}", // 1/4+1/16+1/64+1/256+1/1024
         .expected = Value{Rational(341, 1024)}},
        // G2, negative literal power on a Geo base: (c r^n)^-k = (1/c^k)(1/r^k)^n, still
        // geometric. (2^n)^-2 = (1/4)^n, the same value as ((1/2)^n)^2 above.
        {.id = "G2 negative literal power squared on a geo base",
         .input = "\\sum_{n=1}^{5} (2^{n})^{-2}", // 1/4+1/16+1/64+1/256+1/1024
         .expected = Value{Rational(341, 1024)}},
        // G2 on a fractional-ratio base: ((1/2)^n)^-1 = 2^n, the same value as the plain
        // "geometric sum 2^n" case above.
        {.id = "G2 negative literal power on a fractional-ratio geo base",
         .input = "\\sum_{n=1}^{5} ((1/2)^{n})^{-1}", // 2+4+8+16+32
         .expected = Value{Rational(62)}},
        {.id = "var-free product", .input = "\\prod_{n=1}^{5} 3", .expected = Value{Rational(243)}},
        {.id = "var-free fractional product",
         .input = "\\prod_{n=1}^{10} (1/2)",
         .expected = Value{Rational(1, 1024)}},
        {.id = "var-free negative product",
         .input = "\\prod_{n=1}^{5} (-2)",
         .expected = Value{Rational(-32)}},
        // G3: like-term folding, c1 r^n + c2 r^n = (c1+c2) r^n, for equal ratios.
        {.id = "G3 like term: 2^n + 2^n doubles the coefficient",
         .input = "\\sum_{n=1}^{4} (2^{n}+2^{n})", // 2*(2+4+8+16)
         .expected = Value{Rational(60)}},
        {.id = "G3 like term: 3*2^n + 2^n combines to 4*2^n",
         .input = "\\sum_{n=1}^{4} (3*2^{n}+2^{n})", // 4*(2+4+8+16)
         .expected = Value{Rational(120)}},
        {.id = "G3 like term: 2^n/2 + 2^n combines to (3/2)*2^n",
         .input = "\\sum_{n=1}^{4} (2^{n}/2+2^{n})", // (3/2)*(2+4+8+16)
         .expected = Value{Rational(45)}},
        // Geometric product: exponents add across a product, c^count * r^E where
        // E = sum_{n=a}^{b} n.
        {.id = "geometric product 2^n",
         .input = "\\prod_{n=1}^{5} 2^{n}", // 2*4*8*16*32
         .expected = Value{Rational(32768)}},
        {.id = "geometric product with a leading coefficient",
         .input = "\\prod_{n=1}^{4} 3*2^{n}", // (3*2)*(3*4)*(3*8)*(3*16)
         .expected = Value{Rational(82944)}},
        {.id = "geometric product with a fractional ratio",
         .input = "\\prod_{n=1}^{4} (1/2)^{n}", // (1/2)*(1/4)*(1/8)*(1/16)
         .expected = Value{Rational(1, 1024)}},
        {.id = "geometric product over a range straddling zero, E == 0",
         .input = "\\prod_{n=-2}^{2} 2^{n}", // 2^-2 * 2^-1 * 2^0 * 2^1 * 2^2, E = 0
         .expected = Value{Rational(1)}},
        {.id = "geometric product with a negative E gives a reciprocal",
         .input = "\\prod_{n=-3}^{-1} 2^{n}", // 2^-3 * 2^-2 * 2^-1, E = -6
         .expected = Value{Rational(1, 64)}},
        {.id = "geometric product with a negative ratio, E even",
         .input = "\\prod_{n=1}^{4} (-2)^{n}", // E = 10
         .expected = Value{Rational(1024)}},
        {.id = "geometric product with a negative ratio, E odd",
         .input = "\\prod_{n=1}^{5} (-2)^{n}", // E = 15
         .expected = Value{Rational(-32768)}},
        // Range 4..6 throughout below: it clears 1/(n-3)'s and n/(n-2)'s poles in the sibling
        // brute table, so one range serves every body.
        {.id = "bare variable body", .input = "\\sum_{n=4}^{6} n", .expected = Value{Rational(15)}},
        // The parens are load-bearing: bare, the top-level `-` would end the sum body.
        {.id = "quadratic minus linear",
         .input = "\\sum_{n=4}^{6} (n^{2}-3n)",
         .expected = Value{Rational(32)}},
        {.id = "polynomial over a constant divisor, Op arm",
         .input = "\\sum_{n=4}^{6} (n^{2}-1)/2",
         .expected = Value{Rational(37)}},
        {.id = "linear with a coefficient",
         .input = "\\sum_{n=4}^{6} 2n",
         .expected = Value{Rational(30)}},
        {.id = "a rational var-free constant body",
         .input = "\\sum_{n=4}^{6} 5",
         .expected = Value{Rational(15)}},
        {.id = "trailing zero coefficient trimmed",
         .input = "\\sum_{n=4}^{6} ((n+1)^{2}-n^{2})", // = sum of 2n+1
         .expected = Value{Rational(33)}},
        {.id = "degree 24 monomial at the cap",
         .input = "\\sum_{n=4}^{6} n^{24}",
         .expected = Value{Rational(4798267458073718177)}},
        {.id = "exact division by the variable, Op arm",
         .input = "\\sum_{n=4}^{6} n^{2}/n",
         .expected = Value{Rational(15)}},
        {.id = "exact division by a linear divisor, Frac arm",
         .input = "\\sum_{n=4}^{6} \\frac{n^{3}-1}{n-1}", // = sum of n^2+n+1
         .expected = Value{Rational(95)}},
        {.id = "a var-free power folds to a constant",
         .input = "\\sum_{n=4}^{6} 2^{-3}",
         .expected = Value{Rational(3, 8)}},
        {.id = "an exponent expression folding to an integer",
         .input = "\\sum_{n=4}^{6} n^{3-1}", // = n^2
         .expected = Value{Rational(77)}},
        {.id = "geometric body over a shifted range",
         .input = "\\sum_{n=4}^{6} 2^{n}", // 16+32+64
         .expected = Value{Rational(112)}},
        {.id = "G2 geo base squared over a shifted range",
         .input = "\\sum_{n=4}^{6} (2^{n})^{2}",
         .expected = Value{Rational(5376)}},
        {.id = "G1 affine exponent over a shifted range",
         .input = "\\sum_{n=4}^{6} 2^{2n}",
         .expected = Value{Rational(5376)}},
        {.id = "a whole constant past kMaxDegree",
         .input = "\\sum_{n=4}^{6} 2^{25}",
         .expected = Value{Rational(100663296)}},
        {.id = "a whole constant past kMaxDegree, negative exponent",
         .input = "\\sum_{n=4}^{6} 2^{-25}",
         .expected = Value{Rational(3, 33554432)}},
        {.id = "the factorial of a constant",
         .input = "\\sum_{n=4}^{6} (n+5!)",
         .expected = Value{Rational(375)}},
    };

    // Each row asserts both the value and that the closed-form path is the one that produced it.
    for (const auto &tc : iterated_closed_cases) {
        test_detail::with_case(ctx, std::string("closed form :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            EXPECT_EQ(ctx, eval_text(c, tc.input), tc.expected);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        });
    }

    // Bodies carrying an irrational constant: the walk keeps the constant's identity, so these
    // close symbolically and only become a double at the end.
    const auto real_of = [&](const char *body) { return std::get<double>(eval_text(c, body)); };
    const double pi = real_of("π");
    const double euler = real_of("e");
    const double boltzmann = real_of("k");
    const double sin_sum = real_of("\\sum_{n=1}^{10} sin(n)");

    const std::vector<NearCase> iterated_symbolic_cases = {
        {.id = "a bare constant body", .input = "\\sum_{n=1}^{4} π", .expected = 4 * pi},
        {.id = "scaled polynomial", .input = "\\sum_{n=1}^{4} π n", .expected = 10 * pi},
        {.id = "scaled square", .input = "\\sum_{n=1}^{4} π n^{2}", .expected = 30 * pi},
        {.id = "a const exponent that is not an integer",
         .input = "\\sum_{n=4}^{6} 2^{1/2}",
         .expected = 4.242640687119286}, // 3*sqrt(2)
        {.id = "scaled geometric", .input = "\\sum_{n=1}^{5} π 2^{n}", .expected = 62 * pi},
        {.id = "polynomial over a constant", .input = "\\sum_{n=1}^{4} n/π", .expected = 10 / pi},
        {.id = "a constant other than pi", .input = "\\sum_{n=1}^{4} e n", .expected = 10 * euler},
        {.id = "scaled trig", .input = "\\sum_{n=1}^{10} π sin(n)", .expected = pi * sin_sum},
        {.id = "trig over a constant",
         .input = "\\sum_{n=1}^{10} sin(n)/π",
         .expected = sin_sum / pi},
        {.id = "a measured physics constant",
         .input = "\\sum_{n=1}^{10} k sin(n)",
         .expected = boltzmann * sin_sum},
        {.id = "equal symbols add",
         .input = "\\sum_{n=1}^{4} (π n^{2} + π n)",
         .expected = 40 * pi},
        {.id = "a literal power raises the symbol",
         .input = "\\sum_{n=1}^{4} (π n)^{2}",
         .expected = 30 * pi * pi},
        {.id = "two constants in one product",
         .input = "\\sum_{n=1}^{4} π e n",
         .expected = 10 * pi * euler},
        {.id = "unlike symbols still close, as one number",
         .input = "\\sum_{n=1}^{4} (5 + π)",
         .expected = 4 * (5 + pi)},
        {.id = "unlike symbols on a polynomial",
         .input = "\\sum_{n=1}^{4} (π n^{2} + n)",
         .expected = 30 * pi + 10},
    };

    for (const auto &tc : iterated_symbolic_cases) {
        test_detail::with_case(ctx, std::string("iterated symbolic :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            const Value v = eval_text(c, tc.input);
            EXPECT_EQ(ctx, std::holds_alternative<double>(v), true);
            EXPECT_EQ(ctx, near_rel(std::get<double>(v), tc.expected), true);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        });
    }

    // Every pi cancels at the coefficient level, so this is 2n^2 - n and never becomes a double.
    test_detail::with_case(ctx, "iterated symbolic :: a body whose constants cancel exactly", [&] {
        tcalc::eval::reset_closed_form_taken();
        EXPECT_EQ(
            ctx,
            eval_text(c, "\\sum_{n=1}^{4} ((π-n)^{2} - π^{2} + n^{2} + 2π n - n)"),
            Value{Rational(50)});
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
    });

    // A double-bound variable is a symbol too, so it cancels the same way.
    test_detail::with_case(ctx, "iterated symbolic :: a double-bound variable cancels", [&] {
        session_vars().clear();
        session_vars().set("A", Value{0.3});
        tcalc::eval::reset_closed_form_taken();
        EXPECT_EQ(ctx, eval_text(c, "\\sum_{n=1}^{4} (A n - A n + n)"), Value{Rational(10)});
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        session_vars().clear();
    });

    // The exponent side keeps its guard: n^{pi} has no closed form, and without the guard the
    // walk reads the exponent's rational part as 1 and answers `sum n`.
    test_detail::with_case(ctx, "iterated symbolic :: a symbol in an exponent declines", [&] {
        tcalc::eval::reset_closed_form_taken();
        const Value v = eval_text(c, "\\sum_{n=1}^{4} n^{π}");
        const double want =
            std::pow(1.0, pi) + std::pow(2.0, pi) + std::pow(3.0, pi) + std::pow(4.0, pi);
        EXPECT_EQ(ctx, near_rel(std::get<double>(v), want), true);
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), false);
    });

    // A constant in the RATIO, not the coefficient: the ratio cannot factor out of the sum, so
    // these resolve to a double before the geometric formula runs.
    const auto powers = [](double base) {
        double acc = 0.0;
        for (int m = 1; m <= 4; ++m)
            acc += std::pow(base, m);
        return acc;
    };

    const std::vector<NearCase> iterated_symbolic_ratio_cases = {
        {.id = "a constant as the ratio", .input = "\\sum_{n=1}^{4} π^{n}", .expected = powers(pi)},
        {.id = "a constant inside the base",
         .input = "\\sum_{n=1}^{4} (2π)^{n}",
         .expected = powers(2 * pi)},
        {.id = "a constant in an affine exponent",
         .input = "\\sum_{n=1}^{4} 2^{π n}",
         .expected = powers(std::pow(2.0, pi))},
    };

    for (const auto &tc : iterated_symbolic_ratio_cases) {
        test_detail::with_case(ctx, std::string("iterated symbolic ratio :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            const Value v = eval_text(c, tc.input);
            EXPECT_EQ(ctx, std::holds_alternative<double>(v), true);
            EXPECT_EQ(ctx, near_rel(std::get<double>(v), tc.expected), true);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        });
    }

    // A zero-valued symbol is a zero divisor whatever the coefficient says.
    test_detail::with_case(
        ctx, "iterated symbolic :: a zero-valued variable is a zero divisor", [&] {
            session_vars().clear();
            session_vars().set("Z", Value{0.0});
            EXPECT_THROWS(ctx, eval_text(c, "\\sum_{n=1}^{3} n/Z"));
            EXPECT_THROWS(ctx, eval_text(c, "\\sum_{n=1}^{3} sin(n)/Z"));
            session_vars().clear();
        });

    // Past either end of double's range the sum is still a number: it lands in BigReal, as term by
    // term does. The ratio itself is a double, so the two agree to its rounding once per term:
    // 3.4e-13 is 3000 terms of 2^-53.
    const std::vector<std::string> real_ratio_past_double_cases = {
        "\\sum_{n=1}^{1000} π^{n}",
        "\\sum_{n=1000}^{1005} π^{-n}",
    };
    for (const std::string &input : real_ratio_past_double_cases) {
        test_detail::with_case(ctx, "closed form :: a real ratio past double :: " + input, [&] {
            tcalc::eval::set_closed_forms_enabled(false);
            const Value brute = eval_text(c, input.c_str());
            tcalc::eval::set_closed_forms_enabled(true);
            tcalc::eval::reset_closed_form_taken();
            const Value closed = eval_text(c, input.c_str());
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
            const auto *want = std::get_if<BigReal>(&brute);
            const auto *got = std::get_if<BigReal>(&closed);
            EXPECT_EQ(ctx, want != nullptr && got != nullptr, true);
            if (want != nullptr && got != nullptr)
                EXPECT_EQ(
                    ctx,
                    boost::multiprecision::abs(*got - *want) <= *want * BigReal("3.4e-13"),
                    true);
        });
    }

    // Arm-ladder agreement, the point of the geometric-product approach: closed and brute must
    // land in the very same arm (Rational/double/BigReal) at every range, not merely the same
    // numeric value. Compared live against brute (not a hardcoded literal) so a future rewrite
    // that reintroduces a hand-rolled exactness gate fails here the moment it diverges. A BigReal
    // compares at its documented 50 significant digits, not raw variant equality: brute's
    // incremental multiply and the closed form's direct r^E squaring take different rounding
    // paths through cpp_dec_float's undocumented guard digits past that precision, which is
    // noise, not a real divergence -- Rational and double agree bit-for-bit at every range here.
    test_detail::with_case(
        ctx, "closed form :: geometric product arm ladder matches brute at every range", [&] {
            const char *bodies[] = {
                "\\prod_{n=1}^{5} 2^{n}",
                "\\prod_{n=1}^{10} 2^{n}",
                "\\prod_{n=1}^{20} 2^{n}",
                "\\prod_{n=1}^{60} 2^{n}",
                // The fraction cancels, so the product is whole.
                "\\prod_{n=1}^{30} 1/2*2^{n}",
                "\\prod_{n=1}^{40} 3/2*(2/3)^{n}",
            };
            for (const char *body : bodies) {
                tcalc::eval::set_closed_forms_enabled(false);
                const Value brute = eval_text(c, body);
                tcalc::eval::set_closed_forms_enabled(true);
                tcalc::eval::reset_closed_form_taken();
                const Value closed = eval_text(c, body);
                EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
                EXPECT_EQ(ctx, arm_of(closed), arm_of(brute));
                if (const auto *b = std::get_if<BigReal>(&brute)) {
                    // Deliberately NOT `closed == brute` here: raw variant equality on two
                    // independently-computed BigReals compares cpp_dec_float's full internal
                    // digit count, which exceeds the type's documented 50-significant-digit
                    // precision. Brute's incremental multiply and the closed form's direct r^E
                    // squaring take different rounding paths through those extra undocumented
                    // guard digits and disagree there even though both are correct to 50
                    // significant digits -- measured, not assumed: raw `==` fails here today. Do
                    // not "tighten" this back to `==`; compare at the documented precision.
                    const auto *cl = std::get_if<BigReal>(&closed);
                    const bool same_at_precision =
                        cl != nullptr && cl->str(50, std::ios_base::scientific) ==
                                             b->str(50, std::ios_base::scientific);
                    EXPECT_EQ(ctx, same_at_precision, true);
                } else {
                    // Rational and double DO agree bit-for-bit at these ranges (verified), so
                    // exact equality is the right, stronger check for those two arms.
                    EXPECT_EQ(ctx, closed, brute);
                }
            }
        });

    // Composition with the normalisation rules already on this branch (G1's affine exponent,
    // G2's geo base under a literal power): all three spellings of 4^n must land on the same
    // value once the product side closes them too.
    test_detail::with_case(
        ctx, "closed form :: geometric product composes with affine exponent and geo-base G2", [&] {
            tcalc::eval::set_closed_forms_enabled(false);
            const Value brute = eval_text(c, "\\prod_{n=1}^{10} 4^{n}");
            tcalc::eval::set_closed_forms_enabled(true);
            // Reset and check around each call, not once across all three: the flag is a
            // single yes/no, so only a per-call check can prove each of the three spellings
            // closed rather than just one of them.
            tcalc::eval::reset_closed_form_taken();
            const Value affine_exp = eval_text(c, "\\prod_{n=1}^{10} 2^{2n}");
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
            tcalc::eval::reset_closed_form_taken();
            const Value geo_pow = eval_text(c, "\\prod_{n=1}^{10} (2^{n})^{2}");
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
            tcalc::eval::reset_closed_form_taken();
            const Value plain = eval_text(c, "\\prod_{n=1}^{10} 4^{n}");
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
            EXPECT_EQ(ctx, affine_exp, brute);
            EXPECT_EQ(ctx, geo_pow, brute);
            EXPECT_EQ(ctx, plain, brute);
        });

    // Closes rather than loops: a million-term range under a 20 ms budget would blow straight
    // through it if brute ran, so a returned value (not a timeout) proves the closed form
    // short-circuited before the loop ever started.
    test_detail::with_case(
        ctx, "closed form :: geometric product over a million terms closes, not loops", [&] {
            tcalc::eval::set_eval_time_budget_ms(20);
            bool threw = false;
            std::optional<Value> v;
            try {
                v = eval_text(c, "\\prod_{n=1}^{1000000} 2^{n}");
            } catch (const CalculatorError &) {
                threw = true;
            }
            tcalc::eval::set_eval_time_budget_ms(0); // restore the unlimited default
            EXPECT_EQ(ctx, threw, false);
            EXPECT_EQ(ctx, v.has_value() && arm_of(*v) == Arm::Big, true);
        });

    // Unsimplifiable rational bodies (nonzero remainder) whose divisor hits zero inside the
    // range: they decline the closed form, brute-force, and raise the calc's math error at the
    // zero point. The point is that the app errors gracefully, not that it crashes or loops.
    const std::vector<const char *> brute_zero_divisor_cases = {
        "\\sum_{n=1}^{5} 1/(n-3)",        // 1/(n-3): brute, n=3 -> 1/0
        "\\sum_{n=1}^{5} \\frac{n}{n-2}", // n/(n-2): remainder 2, brute, n=2 -> n/0
    };
    for (const char *s : brute_zero_divisor_cases) {
        test_detail::with_case(
            ctx, std::string("iterated brute :: unsimplifiable zero divisor errors :: ") + s, [&] {
                EXPECT_THROWS(ctx, eval_text(c, s));
                try {
                    eval_text(c, s);
                } catch (const CalculatorError &e) {
                    EXPECT_EQ(ctx, std::string(e.what()), std::string("Math error"));
                }
            });
    }

    // Bodies that FALL to brute force (not a polynomial for a sum, degree >= 1 for a product).
    // Brute still computes the correct value; the closed-form matcher just declines.
    const std::vector<EvalCase> iterated_brute_cases = {
        {.id = "sum: division by the variable",
         .input = "\\sum_{n=1}^{4} 1/n",
         .expected = Value{Rational(25, 12)}},
        {.id = "sum: a postfix factorial",
         .input = "\\sum_{n=1}^{4} n!",
         .expected = Value{Rational(33)}},
        {.id = "sum: a function-call mask",
         .input = "\\sum_{n=1}^{3} n(1-mod(n,2))",
         .expected = Value{Rational(2)}},
        {.id = "sum: a divisor containing the variable",
         .input = "\\sum_{n=1}^{3} \\frac{n^{2}}{n+1}",
         .expected = Value{Rational(49, 12)}},
        {.id = "product: degree-1 body",
         .input = "\\prod_{n=1}^{4} n",
         .expected = Value{Rational(24)}},
        {.id = "product: a shifted linear body",
         .input = "\\prod_{n=1}^{4} (n+1)",
         .expected = Value{Rational(120)}},
        {.id = "product: squares",
         .input = "\\prod_{n=1}^{3} n^{2}",
         .expected = Value{Rational(36)}},
        {.id = "product: a body with a coefficient",
         .input = "\\prod_{n=1}^{4} 2n",
         .expected = Value{Rational(384)}},
        {.id = "product: a non-monomial body",
         .input = "\\prod_{n=1}^{3} (n^{2}+1)",
         .expected = Value{Rational(100)}},
        // G3 still declines: different ratios are genuinely two terms (splitting's job, not
        // this task's), and mixed shapes (Geo + Const, Geo + Poly) are not like terms at all.
        {.id = "G3 declines different ratios: 2^n + 3^n",
         .input = "\\sum_{n=1}^{4} (2^{n}+3^{n})", // (2+4+8+16) + (3+9+27+81)
         .expected = Value{Rational(150)}},
        {.id = "G3 declines mixed shape: 2^n + 5",
         .input = "\\sum_{n=1}^{4} (2^{n}+5)", // (2+4+8+16) + 4*5
         .expected = Value{Rational(50)}},
        {.id = "G3 declines mixed shape: 2^n + n^2",
         .input = "\\sum_{n=1}^{4} (2^{n}+n^{2})", // (2+4+8+16) + (1+4+9+16)
         .expected = Value{Rational(60)}},
        // degree 2 exponent: G1 is degree-1 only, so this declines and brute-forces, proving
        // 2^{2n}'s sibling with a nonlinear exponent stays correct (not widened too).
        {.id = "quadratic exponent still brute-forces correctly",
         .input = "\\sum_{n=1}^{3} 2^{n^{2}}", // 2+16+512
         .expected = Value{Rational(530)}},
        // G2 must still decline a variable power on a Geo base: (2^n)^n is 2^(n^2), no closed
        // form. Same value as the quadratic-exponent case above, written the Geo-base way.
        {.id = "G2 declines a variable power on a geo base, brute-forces correctly",
         .input = "\\sum_{n=1}^{3} (2^{n})^{n}", // 2+16+512
         .expected = Value{Rational(530)}},
        // G4's r == 0 decline stays load-bearing: 0^0 == 1 in this calc, so a range starting at
        // n=0 differs from one that does not, even though both bodies are "0^n". Both brute
        // through a zero base, which stays exact (not the type, the number is what matters here:
        // 1 vs 0).
        {.id = "G4 guard: 0^n range including n=0 is 1 (0^0 == 1)",
         .input = "\\sum_{n=0}^{2} 0^{n}",
         .expected = Value{Rational(1)}},
        {.id = "G4 guard: 0^n range excluding n=0 is 0",
         .input = "\\sum_{n=1}^{3} 0^{n}",
         .expected = Value{Rational(0)}},
        // ct_geo declines a zero ratio, so the product branch never sees a Geo term here; the
        // range avoids 0^0, which would make the body's value depend on the bound, not the ratio.
        {.id = "geometric product declines a zero ratio, brute-forces to 0",
         .input = "\\prod_{n=1}^{3} 0^{n}",
         .expected = Value{Rational(0)}},
        {.id = "sum: 1/n over a shifted range",
         .input = "\\sum_{n=4}^{6} 1/n",
         .expected = Value{Rational(37, 60)}},
        {.id = "sum: a divisor depending on the variable",
         .input = "\\sum_{n=4}^{6} 1/(n-3)",
         .expected = Value{Rational(11, 6)}},
        {.id = "sum: a geometric base past kMaxDegree",
         .input = "\\sum_{n=0}^{1} (2*2^{n})^{25}",
         .expected = Value{Rational(1125899940397056)}},
        {.id = "sum: a poly base under a negative exponent",
         .input = "\\sum_{n=4}^{6} n^{-2}",
         .expected = Value{Rational(469, 3600)}},
        {.id = "sum: a nonzero division remainder, Op arm",
         .input = "\\sum_{n=4}^{6} n^{2}/(n+1)",
         .expected = Value{Rational(2627, 210)}},
        {.id = "sum: a nonzero division remainder, Frac arm",
         .input = "\\sum_{n=4}^{6} \\frac{n}{n-2}",
         .expected = Value{Rational(31, 6)}},
    };

    for (const auto &tc : iterated_brute_cases) {
        test_detail::with_case(ctx, std::string("iterated brute :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            EXPECT_EQ(ctx, eval_text(c, tc.input), tc.expected);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), false);
        });
    }

    // The same 4..6 range as the tables above, for bodies whose value cannot be an EvalCase:
    // a Value compares exactly and these are irrational, overflowed or throwing.
    test_detail::with_case(ctx, "closed form :: a trig body over a shifted range", [&] {
        tcalc::eval::reset_closed_form_taken();
        const Value v = eval_text(c, "\\sum_{n=4}^{6} sin(n)");
        EXPECT_EQ(ctx, near_rel(std::get<double>(v), -1.9951422681699926), true);
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
    });

    // Prod raises the base (or ratio) to an exact Pow, which a symbol must not enter: a
    // symbolic base or ratio declines the whole product to brute.
    const std::vector<UnitEvalCase> prod_symbolic_decline_cases = {
        {.id = "symbolic base: pi",
         .input = {"\\prod_{n=1}^{3} pi", kRad},
         .expected = Value{31.006276680299816}},
        {.id = "symbolic ratio: pi^n",
         .input = {"\\prod_{n=1}^{3} pi^{n}", kRad},
         .expected = Value{961.3891935753041}},
    };
    for (const auto &tc : prod_symbolic_decline_cases) {
        test_detail::with_case(ctx, std::string("prod symbolic declines :: ") + tc.id, [&] {
            tcalc::eval::reset_closed_form_taken();
            const Value v = eval_text(c, tc.input.src, tc.input.unit);
            EXPECT_EQ(ctx, near_rel(std::get<double>(v), std::get<double>(tc.expected)), true);
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), false);
        });
    }

    test_detail::with_case(ctx, "iterated brute :: degree 25 is one past the Bernoulli table", [&] {
        // The exact sum overflows int64, so brute lands on BigInt, which holds it whole.
        tcalc::eval::reset_closed_form_taken();
        const Value v = eval_text(c, "\\sum_{n=4}^{6} n^{25}");
        EXPECT_EQ(ctx, v, Value{BigInt("28729437153713497125")});
        EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), false);
    });

    test_detail::with_case(
        ctx, "closed_forms :: a literal-zero divisor throws in both spellings", [&] {
            for (const char *s : {"\\sum_{n=4}^{6} n/0", "\\sum_{n=4}^{6} \\frac{n}{0}"}) {
                EXPECT_THROWS(ctx, eval_text(c, s));
                try {
                    eval_text(c, s);
                } catch (const CalculatorError &e) {
                    EXPECT_EQ(ctx, std::string(e.what()), std::string("Math error"));
                }
            }
        });

    // Neither purely closed nor purely brute: the outer sum's body is the inner \sum token
    // itself, not a polynomial in q, so the outer level declines and brute-forces over q = 1, 2.
    // But each of those two outer iterations binds q to a concrete value before evaluating the
    // inner sum, and qm is then a degree-1 polynomial in m (coefficient q), so the inner level
    // closes on every one of those outer steps.
    test_detail::with_case(
        ctx, "iterated mixed :: nested sum, outer declines, inner closes on every outer step", [&] {
            tcalc::eval::reset_closed_form_taken();
            EXPECT_EQ(ctx, eval_text(c, "\\sum_{q=1}^{2} \\sum_{m=1}^{2} qm"), Value{Rational(9)});
            EXPECT_EQ(ctx, tcalc::eval::closed_form_taken(), true);
        });

    test_detail::with_case(
        ctx, "closed form :: a var-free product at the int64 extremes does not overflow", [&] {
            // first and last sit near the int64 extremes: the count, a BigInt, is far past
            // kMaxIterations, so this throws range-too-large.
            EXPECT_THROWS(
                ctx, eval_text(c, "\\prod_{n=-9223372036854775807}^{9223372036854775807} 3"));
        });

    test_detail::with_case(
        ctx,
        "closed_forms :: division by a literal-zero divisor raises the div-by-zero error",
        [&] {
            // A var-free zero divisor is caught by the matcher itself and throws the calc's
            // normal division error, matching what brute force would have raised anyway.
            EXPECT_THROWS(ctx, eval_text(c, "\\sum_{n=1}^{3} n/0"));
            try {
                eval_text(c, "\\sum_{n=1}^{3} n/0");
            } catch (const CalculatorError &e) {
                EXPECT_EQ(ctx, std::string(e.what()), std::string("Math error"));
            }
        });

    test_detail::with_case(
        ctx,
        "closed_forms :: a huge div-by-zero range reports the math error, not range-too-large",
        [&] {
            // classify_walk walks the body before any size check, so a var-free zero divisor
            // surfaces the real div-by-zero error rather than being masked by a range limit.
            EXPECT_THROWS(ctx, eval_text(c, "\\sum_{n=1}^{2000000} n/0"));
            try {
                eval_text(c, "\\sum_{n=1}^{2000000} n/0");
            } catch (const CalculatorError &e) {
                EXPECT_EQ(ctx, std::string(e.what()), std::string("Math error"));
            }
        });

    // A zero base under a negative affine exponent (0^{-n}) is a division by zero, not a ratio:
    // affine_pow must decline it explicitly rather than letting rat_pow divide by zero, which
    // would otherwise escape as a raw boost exception instead of the calc's own math error.
    test_detail::with_case(
        ctx, "closed form :: a zero base under a negative exponent raises the math error", [&] {
            EXPECT_THROWS(ctx, eval_text(c, "\\sum_{n=1}^{3} 0^{-n}"));
            try {
                eval_text(c, "\\sum_{n=1}^{3} 0^{-n}");
            } catch (const CalculatorError &e) {
                EXPECT_EQ(ctx, std::string(e.what()), std::string("Math error"));
            }
        });
}
