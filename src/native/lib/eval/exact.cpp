/*
 * TCalc - High-performance native scientific calculator
 * Copyright (C) 2026 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "eval/internal/exact.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include <boost/multiprecision/cpp_int.hpp>

#include "calc/internal/helpers.hpp"
#include "calc/pub/error_messages.hpp"
#include "eval/internal/closed_forms.hpp"
#include "eval/internal/helpers.hpp"
#include "eval/pub/eval.hpp"
#include "parser/internal/helpers.hpp"
#include "parser/pub/consts.hpp"
#include "types.hpp"

namespace tcalc::eval::exact {
namespace {

using BigInt = boost::multiprecision::cpp_int;
using ops::OpId;
using parser::LatexKind;
using parser::Token;
using parser::TokenKind;

/// The trig function an op id names. OpId has too many enumerators for a switch to be exhaustive,
/// so a row wrongly added for a fourth op declines here rather than computing some other function.
std::optional<Calculator::TrigFn> trig_fn_of(OpId id) {
    switch (id) {
    case OpId::Sin:
        return Calculator::TrigFn::Sin;
    case OpId::Cos:
        return Calculator::TrigFn::Cos;
    case OpId::Tan:
        return Calculator::TrigFn::Tan;
    default:
        return std::nullopt;
    }
}

/// sin or cos of pi*t: exact where the table has it, the folded numeric value otherwise.
Value at_half_turns(const Calculator &c, Calculator::TrigFn fn, const Rational &t) {
    const auto exact = c.exact_half_turns(fn, t);
    return exact ? Value{*exact} : Value{c.real_half_turns(fn, t)};
}

/// Degrees and grads, read from the already-evaluated operand: no token walk needed.
std::optional<Value>
trig_from_value(OpId id, const Value &arg, const Calculator &c, Calculator::AngleUnit unit) {
    if (unit == Calculator::AngleUnit::RAD)
        return std::nullopt;
    const auto fn = trig_fn_of(id);
    const auto a = to_rational(arg);
    if (!fn || !a)
        return std::nullopt;
    const auto t = c.half_turns(*a, unit);
    if (!t)
        return std::nullopt;
    return at_half_turns(c, *fn, *t);
}

/// Peel any wrapping single-element parens: `(log(56))` and `((3^{5}))` reach the row inside
/// unchanged. Empty means a paren wrapped something other than exactly one element.
std::span<const Token> unwrap_paren(std::span<const Token> row) {
    while (row.size() == 1 && row[0].kind == TokenKind::Paren) {
        const auto &paren = std::get<parser::ParenToken>(row[0].data);
        if (paren.elements.size() != 1)
            return {};
        row = parser::element_tokens(paren.elements.front());
    }
    return row;
}

/// The argument row of `log_id`'s call, or an empty span when the row is not exactly that call.
/// Rows arrive here unnormalized, so a based log is still its script token followed by the
/// value. The call form, the base-less prefix form, and any of them wrapped in a single-element
/// paren also reach here.
std::span<const Token> log_argument(OpId log_id, std::span<const Token> row) {
    row = unwrap_paren(row);
    if (row.size() == 1 && row[0].kind == TokenKind::Call) {
        const auto &call = std::get<parser::CallToken>(row[0].data);
        if (call.op_id == log_id && call.args.size() == 1)
            return parser::element_tokens(call.args.front());
        return {};
    }
    if (row.size() != 2)
        return {};
    if (row[0].kind == TokenKind::Op && std::get<parser::OpToken>(row[0].data).op_id == log_id)
        return row.subspan(1);
    const auto scripted = parser::scripted_op(row[0]);
    return scripted && scripted->id == log_id ? row.subspan(1) : std::span<const Token>{};
}

/// Structural row equality. Never by value: reducing e to a double is the error these rules
/// exist to avoid, and a base spelled two ways (`4` against `2^{2}`) declines to the numeric
/// path, which still answers.
bool same_row(std::span<const Token> a, std::span<const Token> b) {
    a = unwrap_paren(a);
    b = unwrap_paren(b);
    // Empty is a paren of other than one element: (x,2) is no base, and matching it would skip
    // its own error.
    return !a.empty() && a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}

/// The base row of a `log_{…} v` row, empty when the row is not one.
std::span<const Token> log_subscript(std::span<const Token> row) {
    // as log_argument does, or a wrapped log_{2} reads as the implicit base ten
    row = unwrap_paren(row);
    if (row.size() != 2)
        return {};
    const auto scripted = parser::scripted_op(row[0]);
    return scripted && scripted->id == OpId::Log ? std::span<const Token>(*scripted->script)
                                                 : std::span<const Token>{};
}

/// u, when base^log_base(u) is exact. The identity holds wherever the logarithm is defined, so
/// the row is walked normally first and its value discarded: arm selection, promotion and every
/// error stay where they already live, and nothing about them is restated here.
std::optional<Value> log_inverse_of(
    OpId log_id, std::span<const Token> row, const Calculator &c, Calculator::AngleUnit unit) {
    const std::span<const Token> arg = log_argument(log_id, row);
    if (arg.empty())
        return std::nullopt;
    eval_row(row, c, unit);
    return eval_row(arg, c, unit);
}

std::optional<Value>
exp_of_log(OpId, std::span<const Token> arg, const Calculator &c, Calculator::AngleUnit unit) {
    return log_inverse_of(OpId::Ln, arg, c, unit);
}

/// The logarithm whose base this row is: e -> Ln, 10 -> Log. A single Const or Number token,
/// checked structurally, so it costs nothing until an exponent has already matched a log call.
std::optional<OpId> log_of_base(std::span<const Token> row) {
    row = unwrap_paren(row);
    if (is_euler_e(row))
        return OpId::Ln;
    if (row.size() != 1)
        return std::nullopt;
    if (row[0].kind == TokenKind::Number &&
        std::get<parser::NumberToken>(row[0].data).value == "10")
        return OpId::Log;
    return std::nullopt;
}

/// Whether `power_base` is the base of a logarithm whose own base row is `log_base`, empty when
/// that logarithm carries no subscript and its base is implicit (ten for `log`, e for `ln`,
/// which `log_of_base` already recognises).
bool base_matches(std::span<const Token> power_base, std::span<const Token> log_base, OpId log_id) {
    return log_base.empty() ? log_of_base(power_base) == log_id : same_row(power_base, log_base);
}

/// A base raised to its own logarithm cancels to the logarithm's argument: e^{ln u} = u,
/// 10^{log u} = u, b^{log_{b} u} = u. The exponent is matched first, structurally, for both
/// candidate logs: most Pow exponents are not a log call at all, so the common case bails there
/// without ever looking at the base. Only once the exponent is known to be a specific log call
/// does the base get checked, and only then does anything get evaluated.
std::optional<Value> pow_of_log(
    std::span<const Token> base,
    std::span<const Token> exponent,
    const Calculator &c,
    Calculator::AngleUnit unit) {
    for (const OpId log_id : {OpId::Ln, OpId::Log}) {
        if (log_argument(log_id, exponent).empty())
            continue;
        if (!base_matches(base, log_subscript(exponent), log_id))
            return std::nullopt;
        return log_inverse_of(log_id, exponent, c, unit);
    }
    return std::nullopt;
}

/// e^{x} as exp of x: the double e raised to x is off by x times e's own error (#241). An empty
/// exponent is left to latex_operands, which reads it as zero.
std::optional<Value> pow_of_e(
    std::span<const Token> base,
    std::span<const Token> exponent,
    const Calculator &c,
    Calculator::AngleUnit unit) {
    if (exponent.empty() || !is_euler_e(base))
        return std::nullopt;
    return apply(c, OpId::Exp, args_of(eval_row(exponent, c, unit)), unit);
}

/// A power's latex rule: the log identity first, so e^{ln u} stays exact, then a power of e.
std::optional<Value> pow_rule(
    std::span<const Token> base,
    std::span<const Token> exponent,
    const Calculator &c,
    Calculator::AngleUnit unit) {
    if (auto v = pow_of_log(base, exponent, c, unit))
        return v;
    return pow_of_e(base, exponent, c, unit);
}

/// The keypad root of e. An empty degree is left to latex_operands, which reads it as two.
std::optional<Value> root_of_e(
    std::span<const Token> base,
    std::span<const Token> degree,
    const Calculator &c,
    Calculator::AngleUnit unit) {
    if (degree.empty() || !is_euler_e(base))
        return std::nullopt;
    return exp_of_root(eval_row(degree, c, unit), c, unit);
}

/// e², e³, e⁻¹, √e and ³√e as exp of the op's own exponent Num/Den.
template <int Num, int Den = 1>
std::optional<Value>
exp_const_power(OpId, std::span<const Token> arg, const Calculator &c, Calculator::AngleUnit unit) {
    if (!is_euler_e(arg))
        return std::nullopt;
    return apply(c, OpId::Exp, args_of(Value{Rational(Num, Den)}), unit);
}

/// log_b(b^k) = k, read off the tokens. Computing b^k first is what loses the answer: 2^{62}
/// is a float by then, and log_2 of it is 62.00000000000001.
std::optional<Value> log_of_power(
    std::span<const Token> base,
    std::span<const Token> value,
    const Calculator &c,
    Calculator::AngleUnit unit) {
    value = unwrap_paren(value);
    if (value.size() != 1 || value[0].kind != TokenKind::Latex)
        return std::nullopt;
    const auto &lx = std::get<parser::LatexToken>(value[0].data);
    // An empty exponent is zero, which latex_operands supplies and eval_row does not.
    if (lx.kind != LatexKind::Pow || lx.right.empty() || !base_matches(lx.left, base, OpId::Log))
        return std::nullopt;
    // The identity holds only at a base whose logarithm is real: at a negative or complex base
    // k ln(b) can leave the principal value's strip, and i^{5} is i, whose log_{i} is 1 (#301).
    // log_b(1) asks the kernel: base 0 and 1 throw, a negative or complex base answers a complex
    // zero, and either way the row's ordinary evaluation decides, errors included. lx.left is
    // the base, since base_matches has already tied it to the logarithm's own.
    try {
        if (!is_num_or_big(apply(
                c,
                OpId::Log,
                std::vector<Value>{Value{std::int64_t{1}}, eval_row(lx.left, c, unit)},
                unit)))
            return std::nullopt;
    } catch (const CalculatorError &) {
        return std::nullopt;
    }
    // A complex k leaves the strip at a positive base too (10 ln 2 is past π), and a list is
    // no exponent at all: the ordinary evaluation gives the principal value or pow's error.
    Value k = eval_row(lx.right, c, unit);
    if (!is_num_or_big(k))
        return std::nullopt;
    return k;
}

/// The forms gcd, lcm, mod and an angle read from their tokens, since past 72 digits their value
/// reaches the kernel rounded (#247, #291, #260).
enum class IntForm : std::uint8_t { Power, Factorial };

/// A power or a factorial argument without its parens and its leading minus.
struct IntRow {
    IntForm form;
    std::span<const Token> row;
    bool negative;
};

bool is_op(const Token &t, OpId id) {
    return t.kind == TokenKind::Op && std::get<parser::OpToken>(t.data).op_id == id;
}

/// The row without its parens and a leading minus, and whether it had the minus.
std::pair<std::span<const Token>, bool> unsigned_row(std::span<const Token> row) {
    row = unwrap_paren(row);
    if (row.empty() || !is_op(row.front(), OpId::Negate))
        return {row, false};
    return {unwrap_paren(row.subspan(1)), true};
}

/// A power with an empty side is not one: its side defaults to 0 (2^{} is 1).
std::optional<IntRow> int_row(std::span<const Token> row) {
    const auto [inner, negative] = unsigned_row(row);
    if (inner.size() == 1 && inner.front().kind == TokenKind::Latex) {
        const auto &lx = std::get<parser::LatexToken>(inner.front().data);
        if (lx.kind == LatexKind::Pow && !lx.left.empty() && !lx.right.empty())
            return IntRow{IntForm::Power, inner, negative};
    }
    if (inner.size() == 2 && is_op(inner.back(), OpId::Fact))
        return IntRow{IntForm::Factorial, inner, negative};
    return std::nullopt;
}

/// An Int64, or a Rational with denominator 1.
std::optional<std::int64_t> int_value(const Value &v) {
    if (const auto *i = std::get_if<std::int64_t>(&v))
        return *i;
    if (const auto *r = std::get_if<Rational>(&v); r && r->denominator() == 1)
        return r->numerator();
    return std::nullopt;
}

/// n!, when n is a whole number and n! is within kMaxIntBits. A negative n is the kernel's error.
std::optional<BigInt> exact_factorial(const Value &x) {
    const auto n = int_value(x);
    if (!n || *n < 0)
        return std::nullopt;
    BigInt product = 1;
    for (std::int64_t i = 2; i <= *n; ++i) {
        product *= i;
        if (boost::multiprecision::msb(product) > calc_detail::kMaxIntBits)
            return std::nullopt;
    }
    return product;
}

/// A power or a factorial whose base, exponent or n shows it is no integer, at any precision.
struct NotInteger {};

/// m^e past kMaxIntBits, never built: gcd, mod and an angle in degrees read it modulo another
/// number.
struct HugePower {
    std::uint64_t base;
    std::uint64_t exponent;
    bool negative;
};

/// A gcd, lcm, mod or angle argument: the exact integer its tokens name, or the value it evaluated
/// to.
using Arg = std::variant<BigInt, Value, NotInteger, HugePower>;

/// A power from its evaluated base and exponent.
Arg power_arg(Value base, Value exponent, const Calculator &c, Calculator::AngleUnit unit) {
    auto b = int_value(base);
    auto e = int_value(exponent);
    // (p/q)^e with q > 1 is no integer for e > 0.
    if (const auto *r = std::get_if<Rational>(&base); r && r->denominator() != 1 && e && *e > 0)
        return NotInteger{};
    // m^(p/q) is an integer only when m is a q-th power r, and then it is r^p.
    if (const auto *r = std::get_if<Rational>(&exponent); b && r && r->denominator() != 1) {
        const auto root = calc_detail::exact_int_root(*b, r->denominator());
        if (!root)
            return NotInteger{};
        b = root;
        e = r->numerator();
    }
    if (b && e && *e >= 0) {
        const std::uint64_t m = calc_detail::magnitude(*b);
        // log2 bounds no base under 2, and the exponent cast below would wrap: 0^{4294967296}
        // would become 0^{0}. Their value is exact.
        if (m >= 2) {
            const auto e64 = static_cast<std::uint64_t>(*e);
            const bool negative = *b < 0 && calc_detail::odd_integer(*e);
            // m^e has e*log2(m) bits past its msb, so the msb bound the others read is this.
            if (static_cast<double>(e64) * std::log2(static_cast<double>(m)) >=
                static_cast<double>(calc_detail::kMaxIntBits + 1))
                return HugePower{m, e64, negative};
            BigInt power = boost::multiprecision::pow(BigInt(m), static_cast<unsigned>(e64));
            return negative ? BigInt(-power) : power;
        }
    }
    return apply(c, OpId::Pow, std::vector<Value>{std::move(base), std::move(exponent)}, unit);
}

/// The row's own minus, on whichever arm it read; a NotInteger has no sign to keep.
Arg negated(Arg arg, const Calculator &c, Calculator::AngleUnit unit) {
    if (auto *n = std::get_if<BigInt>(&arg))
        *n = -*n;
    else if (auto *h = std::get_if<HugePower>(&arg))
        h->negative = !h->negative;
    else if (auto *v = std::get_if<Value>(&arg))
        *v = apply(c, OpId::Negate, std::vector<Value>{std::move(*v)}, unit);
    return arg;
}

/// Each operand row is evaluated once: the exact integer is built from the base and exponent,
/// or n, and the value from them otherwise, in the order eval_latex and eval_op take.
Arg read_int_row(const IntRow &r, const Calculator &c, Calculator::AngleUnit unit) {
    Arg arg;
    switch (r.form) {
    case IntForm::Power: {
        const auto &lx = std::get<parser::LatexToken>(r.row[0].data);
        if (const LatexRule rule = latex_rule(lx.op_id))
            if (auto v = rule(lx.left, lx.right, c, unit)) {
                arg = std::move(*v);
                break;
            }
        arg = power_arg(eval_row(lx.left, c, unit), eval_row(lx.right, c, unit), c, unit);
        break;
    }
    case IntForm::Factorial: {
        Value x = eval_row(r.row.first(1), c, unit);
        // The factorial of a fraction is no integer.
        if (const auto *q = std::get_if<Rational>(&x); q && q->denominator() != 1)
            arg = NotInteger{};
        else if (auto n = exact_factorial(x))
            arg = std::move(*n);
        else
            arg = apply(c, OpId::Fact, std::vector<Value>{std::move(x)}, unit);
        break;
    }
    }
    if (r.negative)
        return negated(std::move(arg), c, unit);
    return arg;
}

/// gcd or lcm with each power or factorial argument read from its tokens. Declines, before
/// evaluating anything, when no argument is one or one is empty: the kernel path then runs as
/// usual and reports the empty one where it reaches it.
/// Identity is the step's identity element, the fold before any argument: 0 for gcd, 1 for lcm.
template <calc_detail::BigStep Step, calc_detail::PowerStep Power, int Identity>
std::optional<Value> fold_rule(
    OpId id,
    std::span<const parser::ParenElement> args,
    const Calculator &c,
    Calculator::AngleUnit unit) {
    if (std::ranges::any_of(args, [](const parser::ParenElement &arg) {
            return parser::element_tokens(arg).empty();
        }))
        return std::nullopt;
    std::size_t first = 0;
    std::optional<IntRow> shape;
    while (first < args.size() && !(shape = int_row(parser::element_tokens(args[first]))))
        ++first;
    if (!shape)
        return std::nullopt;

    // Every argument is evaluated before any is folded, as the dataset is before the kernel.
    std::vector<Arg> read;
    read.reserve(args.size());
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto row = parser::element_tokens(args[i]);
        if (i > first)
            shape = int_row(row);
        if (i >= first && shape) {
            read.push_back(read_int_row(*shape, c, unit));
            continue;
        }
        Value v = eval_row(row, c, unit);
        // A collection beside other arguments is the dataset's error, which the kernel path
        // reports; only the arguments up to it run twice, on the way to that error.
        if (std::holds_alternative<Collection>(v))
            return std::nullopt;
        read.emplace_back(std::move(v));
    }

    const std::string name(ops::op_spec(id)->symbol);
    BigInt acc = Identity;
    const auto fold = [&acc](const BigInt &n) { acc = Step(acc, n); };
    // A power past kMaxIntBits joins last, read against everything else.
    std::vector<const HugePower *> huge;
    for (const Arg &arg : read)
        std::visit(
            [&](const auto &a) {
                using T = std::decay_t<decltype(a)>;
                if constexpr (std::is_same_v<T, BigInt>)
                    fold(a);
                else if constexpr (std::is_same_v<T, Value>)
                    fold(calc_detail::int_operand(a, name.c_str()));
                else if constexpr (std::is_same_v<T, NotInteger>)
                    throw CalculatorError(errmsg::integers_only(name).c_str());
                else {
                    static_assert(std::is_same_v<T, HugePower>);
                    huge.push_back(&a);
                }
            },
            arg);
    for (const HugePower *p : huge)
        acc = Power(acc, p->base, p->exponent);
    return to_value(calc_detail::item_of(acc));
}

/// A Number token too short, with no exponent, to name an integer past 10^72.
bool short_number(const Token &t) {
    const std::string &text = std::get<parser::NumberToken>(t.data).value;
    return text.size() <= static_cast<std::size_t>(calc_detail::kExactBigDigits) &&
           text.find_first_of(kExponentMarks) == std::string::npos;
}

/// A lone short number, a letter or a constant: what most calls and an iterated loop pass, and
/// no integer past 10^72, so it leaves before any reader runs (20 ns of mod(30,7), findings).
bool plain_operand(std::span<const Token> row) {
    return row.size() == 1 && row.front().kind != TokenKind::Latex &&
           row.front().kind != TokenKind::Paren &&
           (row.front().kind != TokenKind::Number || short_number(row.front()));
}

/// The text of a lone literal, its minus and parens aside, long enough to name an integer past
/// 10^72; null for any other row.
const std::string *long_literal(std::span<const Token> row) {
    const auto inner = unsigned_row(row).first;
    if (inner.size() != 1 || inner.front().kind != TokenKind::Number || short_number(inner.front()))
        return nullptr;
    return &std::get<parser::NumberToken>(inner.front().data).value;
}

/// The integer of a lone literal BigReal holds whole (9e400), from its value and its text
/// (long_literal's; none for a null one), whose digits are counted and exponent never parsed
/// (#333).
std::optional<BigInt> held_literal(const std::string *text, const Value &value) {
    // 1e1000000000 would build a billion-digit integer; gcd builds none past this either.
    static const BigReal kBuiltBelow =
        boost::multiprecision::ldexp(BigReal(1), static_cast<int>(calc_detail::kMaxIntBits + 1));
    const auto *b = std::get_if<BigReal>(&value);
    if (text == nullptr || b == nullptr || !calc_detail::whole(*b) ||
        boost::multiprecision::abs(*b) >= kBuiltBelow ||
        tcalc::detail::significant_digits(*text) > calc_detail::kExactBigDigits)
        return std::nullopt;
    const BigInt n = calc_detail::whole_of(*b);
    return *b < 0 ? BigInt(-n) : n;
}

/// The divisor as an exact rational: an integer or a fraction, a whole double below 2^53 (2e0),
/// a whole BigReal below 10^72 (3^{100}), or a literal BigReal holds whole (3e400), whose sign
/// the remainder never reads.
std::optional<CppRat> exact_divisor(const Value &d, std::span<const Token> row) {
    if (auto r = const_coeff(d))
        return r;
    if (const auto *x = std::get_if<double>(&d);
        x != nullptr && calc_detail::whole(*x) &&
        std::fabs(*x) < static_cast<double>(kExactIntLimit))
        return CppRat(static_cast<std::int64_t>(*x));
    const auto *b = std::get_if<BigReal>(&d);
    if (b == nullptr)
        return std::nullopt;
    if (calc_detail::past_exact_digits(*b))
        return held_literal(long_literal(row), d);
    const BigReal n = calc_detail::snap_integer(*b);
    if (!calc_detail::whole(n))
        return std::nullopt;
    return CppRat(calc_detail::whole_of(n));
}

/// m^e mod p/q, truncated toward zero and signed as m^e, without building m^e.
CppRat huge_mod(const HugePower &a, const BigInt &p, const BigInt &q) {
    const BigInt modulus = boost::multiprecision::abs(p);
    BigInt rest =
        boost::multiprecision::powm(BigInt(a.base), a.exponent, modulus) * (q % modulus) % modulus;
    return CppRat(a.negative ? BigInt(-rest) : rest, q);
}

/// A BigInt or a HugePower past 10^72 mod p/q, truncated toward zero and signed as it.
CppRat exact_rest(const Arg &a, const BigInt &p, const BigInt &q) {
    if (const auto *n = std::get_if<BigInt>(&a))
        return CppRat(*n * q % p, q);
    return huge_mod(std::get<HugePower>(a), p, q);
}

/// mod whose dividend its tokens name: past 10^72 the remainder is taken exactly, since it is
/// made of the digits BigReal would lose (#291); below, the value takes master's path.
std::optional<Value> mod_rule(
    OpId id,
    std::span<const parser::ParenElement> args,
    const Calculator &c,
    Calculator::AngleUnit unit) {
    // mod(2^{3}) is the call's arity error, mod(2^{3},) its empty element.
    if (args.size() != ops::kBinaryOperands)
        return std::nullopt;
    const auto top = parser::element_tokens(args.front());
    const auto bottom = parser::element_tokens(args.back());
    if (top.empty() || bottom.empty())
        return std::nullopt;
    if (plain_operand(top))
        return std::nullopt;
    // A literal is read once: held whole it is the integer, else its value takes master's path.
    Arg dividend;
    if (const auto shape = int_row(top)) {
        dividend = read_int_row(*shape, c, unit);
    } else if (const std::string *text = long_literal(top)) {
        Value value = eval_element(top, c, unit);
        const auto n = held_literal(text, value);
        dividend = n ? Arg{*n} : Arg{std::move(value)};
    } else {
        return std::nullopt;
    }
    // A power that is no integer (2.5^{3}) has no value here; the call takes it.
    if (std::holds_alternative<NotInteger>(dividend))
        return std::nullopt;
    Value divisor = eval_element(bottom, c, unit);
    // mod(2^{3},[1,2]) and mod(2^{300},i) are the call's own errors.
    if (!is_num_or_big(divisor))
        return std::nullopt;

    const auto *n = std::get_if<BigInt>(&dividend);
    if (n != nullptr && !calc_detail::past_exact_digits(*n))
        return apply(c, id, args_of(value_from_big_rational(CppRat(*n)), std::move(divisor)), unit);
    if (auto *v = std::get_if<Value>(&dividend))
        return apply(c, id, args_of(std::move(*v), std::move(divisor)), unit);
    // mod(2^{300},π): the remainder is made of digits the divisor does not hold.
    const auto y = exact_divisor(divisor, bottom);
    if (!y)
        throw CalculatorError(std::string(errmsg::kNeedsMultiprecision));
    calc_detail::require(*y != 0);
    const auto [p, q] = calc_detail::rational_parts(*y);
    const CppRat rest = exact_rest(dividend, p, q);
    // As wide as a held divisor (mod(1e400,3e400)), the remainder is item_of's to round: BigReal
    // of a cpp_int puts noise in the guard digits.
    if (const BigInt &r = boost::multiprecision::numerator(rest); calc_detail::past_exact_digits(r))
        return to_value(calc_detail::item_of(r));
    return Value{cpp_rat_to_big(rest)};
}

/// sin, cos, tan or ∠ of a power, a factorial or a long literal, evaluated once. A BigReal past
/// 10^72 has lost the turns they read, so the integer its tokens name is read again from them,
/// exactly (#260). Any other row, a stray paren the infix form hands over included, is the call's.
std::optional<Value>
angle_of(OpId id, std::span<const Token> arg, const Calculator &c, Calculator::AngleUnit unit) {
    if (plain_operand(arg))
        return std::nullopt;
    const auto shape = int_row(arg);
    const std::string *text = shape ? nullptr : long_literal(arg);
    if (!shape && text == nullptr)
        return std::nullopt;
    Value v = eval_element(arg, c, unit);
    if (const auto *b = std::get_if<BigReal>(&v);
        b != nullptr && calc_detail::past_exact_digits(*b)) {
        // A power that is no integer (2.5^{200}) names none, and apply answers it nmm.
        Arg read = NotInteger{};
        if (shape)
            read = read_int_row(*shape, c, unit);
        else if (const auto held = held_literal(text, v))
            read = *held;
        const auto *n = std::get_if<BigInt>(&read);
        if (unit != Calculator::AngleUnit::RAD &&
            (n != nullptr || std::holds_alternative<HugePower>(read))) {
            // Whole turns off, exactly: the BigReal kernel reads the rest in full, as it reads 280.
            const auto turn = static_cast<std::int64_t>(calc_detail::turn_of(unit));
            v = Value{cpp_rat_to_big(exact_rest(read, turn, 1))};
        } else if (n != nullptr) {
            const auto h = calc_detail::wide_sin_cos(*n);
            const auto fn = trig_fn_of(id);
            // ∠ has no trig function of its own: its value is cos + i sin.
            return fn ? Value{calc_detail::trig_of(*fn, h)}
                      : Value{calc_detail::big_complex(h.cos, h.sin)};
        }
        // m^e past kMaxIntBits in radians costs more than the 4.6 ms measured at 10^4900.
    }
    if (auto t = trig_from_value(id, v, c, unit))
        return t;
    return apply(c, id, args_of(std::move(v)), unit);
}

/// Radians, read from the argument's own tokens: a rational multiple of pi survives here, the
/// collapsed double does not. Any other argument is angle_of's.
std::optional<Value> trig_from_tokens(
    OpId id, std::span<const Token> arg, const Calculator &c, Calculator::AngleUnit unit) {
    const auto fn = trig_fn_of(id);
    if (!fn)
        return std::nullopt;
    // A lone Number or Char holds no constant, and that is what an iterated loop passes a
    // million times, so it must not reach the allocating walk.
    std::vector<Token> scratch;
    if (unit == Calculator::AngleUnit::RAD &&
        (arg.size() != 1 || arg.front().kind == TokenKind::Const ||
         arg.front().kind == TokenKind::Paren || arg.front().kind == TokenKind::Latex))
        if (const auto s = scalar_of_tokens(rpn_of(arg, scratch)))
            if (const auto t = scalar_half_turns(*s, c, Calculator::AngleUnit::RAD))
                return at_half_turns(c, *fn, *t);
    return angle_of(id, arg, c, unit);
}

struct ExactRow {
    OpId id;
    TokenRule from_tokens;
    ValueRule from_value;
    LatexRule from_latex;
    CallRule from_call;
};

constexpr std::array kExactRows{
    ExactRow{OpId::Sin, trig_from_tokens, trig_from_value, nullptr, nullptr},
    ExactRow{OpId::Cos, trig_from_tokens, trig_from_value, nullptr, nullptr},
    ExactRow{OpId::Tan, trig_from_tokens, trig_from_value, nullptr, nullptr},
    ExactRow{OpId::Exp, exp_of_log, nullptr, nullptr, nullptr},
    ExactRow{OpId::Pow, nullptr, nullptr, pow_rule, nullptr},
    ExactRow{OpId::Root, nullptr, nullptr, root_of_e, nullptr},
    ExactRow{OpId::Sqr, exp_const_power<kSquare>, nullptr, nullptr, nullptr},
    ExactRow{OpId::Cube, exp_const_power<kCube>, nullptr, nullptr, nullptr},
    ExactRow{OpId::Recip, exp_const_power<ops::kReciprocal>, nullptr, nullptr, nullptr},
    ExactRow{OpId::Sqrt, exp_const_power<1, kSquare>, nullptr, nullptr, nullptr},
    ExactRow{OpId::Cbrt, exp_const_power<1, kCube>, nullptr, nullptr, nullptr},
    ExactRow{OpId::Log, nullptr, nullptr, log_of_power, nullptr},
    ExactRow{OpId::Polar, angle_of, nullptr, nullptr, nullptr},
    ExactRow{OpId::Mod, nullptr, nullptr, nullptr, mod_rule},
    ExactRow{
        OpId::Gcd,
        nullptr,
        nullptr,
        nullptr,
        fold_rule<calc_detail::gcd_of, calc_detail::gcd_power, 0>},
    ExactRow{
        OpId::Lcm,
        nullptr,
        nullptr,
        nullptr,
        fold_rule<calc_detail::lcm_of, calc_detail::lcm_power, 1>},
};

// index_by_id rejects an out-of-range or duplicated id at compile time, so the table cannot
// drift out of line with OpId.
constexpr auto kRowsById =
    parser::index_by_id<ExactRow, static_cast<std::size_t>(OpId::Count)>(kExactRows);

/// The token site hands a rule one operand row, which is only the whole call when the call
/// takes one argument.
consteval bool token_rules_take_one_argument() {
    for (const auto &row : kExactRows) {
        if (row.from_tokens == nullptr)
            continue;
        const ops::OpSpec &spec = *ops::op_spec(row.id);
        if (ops::is_call_function(spec) && spec.call_arity != 1)
            return false;
    }
    return true;
}
static_assert(
    token_rules_take_one_argument(),
    "a call function taking more than one argument cannot carry a token rule");

} // namespace

TokenRule token_rule(OpId id) {
    const ExactRow *row = kRowsById[static_cast<std::size_t>(id)];
    return row == nullptr ? nullptr : row->from_tokens;
}

ValueRule value_rule(OpId id) {
    const ExactRow *row = kRowsById[static_cast<std::size_t>(id)];
    return row == nullptr ? nullptr : row->from_value;
}

LatexRule latex_rule(OpId id) {
    const ExactRow *row = kRowsById[static_cast<std::size_t>(id)];
    return row == nullptr ? nullptr : row->from_latex;
}

CallRule call_rule(OpId id) {
    const ExactRow *row = kRowsById[static_cast<std::size_t>(id)];
    return row == nullptr ? nullptr : row->from_call;
}

bool is_euler_e(std::span<const Token> row) {
    row = unwrap_paren(row);
    return row.size() == 1 && row[0].kind == TokenKind::Const &&
           std::get<parser::ConstToken>(row[0].data).id == consts::ConstId::EulerNumber;
}

Value exp_of_root(Value degree, const Calculator &c, Calculator::AngleUnit unit) {
    // A list is exp's error, as e^{[1, 2]} is, not that of the division below.
    if (std::holds_alternative<Collection>(degree))
        return apply(c, OpId::Exp, args_of(std::move(degree)), unit);
    // Div, not Recip: Recip of a complex zero is inf, where 1÷(0i) is the Math error a zero
    // degree gives (#314).
    Value exponent = apply(c, OpId::Div, args_of(Value{std::int64_t{1}}, std::move(degree)), unit);
    return apply(c, OpId::Exp, args_of(std::move(exponent)), unit);
}

} // namespace tcalc::eval::exact
