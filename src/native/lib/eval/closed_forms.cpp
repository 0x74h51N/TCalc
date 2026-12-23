/*
 * TCalc - High-performance native scientific calculator
 * Copyright (C) 2026 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "eval/internal/closed_forms.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <boost/math/constants/constants.hpp>
#include <boost/multiprecision/cpp_int.hpp>
#include "calc/internal/helpers.hpp"
#include "calc/pub/error_messages.hpp"
#include "calc/pub/errors.hpp"
#include "eval/internal/deadline.hpp"
#include "eval/internal/scalar.hpp"
#include "eval/pub/eval.hpp"
#include "eval/pub/literal.hpp"
#include "eval/pub/varstore.hpp"
#include "parser/pub/consts.hpp"
#include "types.hpp"

namespace tcalc::eval {

using ops::OpId;
using parser::LatexKind;
using parser::Token;
using parser::TokenKind;

namespace {

// Built on first use, so a throw reaches the caller, not the static initialization.
const Scalar &scalar_zero() {
    static const Scalar kScalarZero = scalar_rational(CppRat(0));
    return kScalarZero;
}
const Scalar &scalar_one() {
    static const Scalar kScalarOne = scalar_rational(CppRat(1));
    return kScalarOne;
}

// Bernoulli numbers B_0..B_24, B_1 = +1/2 convention. Odd B_(>=3) are zero.
// See: https://en.wikipedia.org/wiki/Bernoulli_number
//      https://www.bernoulli.org/
// B_0..B_24: Faulhaber's sums need no higher degree.
constexpr std::size_t kBernoulliCount = 25;

const std::array<CppRat, kBernoulliCount> &bernoulli_numbers() {
    static const std::array<CppRat, kBernoulliCount> kBernoulli = {
        CppRat(1),
        CppRat(1, 2),
        CppRat(1, 6),
        CppRat(0),
        CppRat(-1, 30),
        CppRat(0),
        CppRat(1, 42),
        CppRat(0),
        CppRat(-1, 30),
        CppRat(0),
        CppRat(5, 66),
        CppRat(0),
        CppRat(-691, 2730),
        CppRat(0),
        CppRat(7, 6),
        CppRat(0),
        CppRat(-3617, 510),
        CppRat(0),
        CppRat(43867, 798),
        CppRat(0),
        CppRat(-174611, 330),
        CppRat(0),
        CppRat(854513, 138),
        CppRat(0),
        CppRat(-236364091, 2730)};
    return kBernoulli;
}

// S_k(m) = sum_{n=1}^{m} n^k, exact.
// Faulhaber in umbral form: S_k(m) = ((B+m)^(k+1) - B^(k+1)) / (k+1), where after
// expanding (B+m)^(k+1) by the binomial theorem each symbolic B^j is the Bernoulli
// number B_j. The subtracted B^(k+1) cancels the j=k+1 term, leaving one plain sum:
//   S_k(m) = 1/(k+1) * sum_{j=0}^{k} C(k+1,j) B_j m^(k+1-j)
// The loop below IS that sum: k+1 terms (one per degree up to k), NOT m iterations (the range).
//
// See: https://en.wikipedia.org/wiki/Faulhaber%27s_formula
//      https://en.wikipedia.org/wiki/Umbral_calculus
//      https://rosettacode.org/wiki/Faulhaber%27s_formula
CppRat S_k(int k, const BigInt &m) {
    CppRat total = 0;
    for (int j = 0; j <= k; ++j) { // one binomial-expansion term per j
        const CppRat &bernoulli = bernoulli_numbers().at(static_cast<std::size_t>(j));
        if (bernoulli == 0)
            continue; // odd B_(>=3) are zero, skip
        BigInt mpow = 1;
        for (int p = 0; p < k + 1 - j; ++p) // mpow = m^(k+1-j)  (exponentiation, not the sum)
            mpow *= m;
        total += CppRat(calc_detail::binom(k + 1, j)) * bernoulli *
                 CppRat(mpow); // C(k+1,j) B_j m^(k+1-j)
    }
    return total / (k + 1); // the 1/(k+1) factor
}

} // namespace

std::optional<Scalar>
faulhaber_sum(const std::vector<Scalar> &coeffs, const BigInt &a, const BigInt &b) {
    // Sum_{n=a}^{b} sum_k c_k n^k = sum_k c_k (S_k(b) - S_k(a-1)).
    const BigInt &bb = b;
    const BigInt aa = a - 1;
    Scalar total = scalar_zero();
    for (std::size_t k = 0; k < coeffs.size(); ++k) {
        if (scalar_is_zero(coeffs[k]))
            continue;
        const auto span = S_k(static_cast<int>(k), bb) - S_k(static_cast<int>(k), aa);
        const auto term = scalar_mul(coeffs[k], scalar_rational(span));
        if (!term)
            return std::nullopt;
        const auto next = scalar_add(total, *term, 1);
        if (!next)
            return std::nullopt;
        total = *next;
    }
    return total;
}

CppRat faulhaber_sum(const std::vector<CppRat> &coeffs, const BigInt &a, const BigInt &b) {
    std::vector<Scalar> s;
    s.reserve(coeffs.size());
    for (const CppRat &c : coeffs)
        s.push_back(scalar_rational(c));
    const auto sum = faulhaber_sum(s, a, b);
    // Symbol-free scalars are plain rational arithmetic, so no slot can overflow and the sum
    // exists. Checked anyway: an unchecked optional is a crash if that ever stops holding.
    if (!sum)
        calc_detail::math_error();
    return sum->coeff;
}

BigReal cpp_rat_to_big(const CppRat &r) {
    const auto &den = boost::multiprecision::denominator(r);
    if (den == 1) {
        return BigReal(boost::multiprecision::numerator(r));
    }
    return tcalc::checked_div(BigReal(boost::multiprecision::numerator(r)), BigReal(den));
}

Value value_from_big_rational(const CppRat &r) {
    const BigInt num = boost::multiprecision::numerator(r);
    const BigInt den = boost::multiprecision::denominator(r);
    const auto n = tcalc::int64_of(num);
    const auto d = tcalc::int64_of(den);
    if (n && d)
        return Value{Rational(*n, *d)};
    // Past int64 the exact value lands where `+` and the brute force put it: a whole one in
    // BigInt, any other in BigReal.
    if (den == 1)
        return tcalc::to_value(num);
    return Value{cpp_rat_to_big(r)};
}

namespace {

/// Read an optional that a classify_walk invariant guarantees is engaged: the walk only ever
/// builds a symbol it has already confirmed resolvable, and nothing rebinds a session variable
/// inside one synchronous evaluation. Raises rather than reading an empty one, so a broken
/// invariant surfaces instead of quietly becoming a wrong number.
template <class T> T unwrap(const std::optional<T> &v, const char *what) {
    if (!v)
        throw std::logic_error(what);
    return *v;
}

// Polynomial ops over Scalar coefficient vectors, "low degree first": index i holds
// the coefficient of x^i, so [c0, c1, c2] is c0 + c1 x + c2 x^2. That convention is
// what makes poly_mul convolve at index ia+ib and trim drop from the back.
using Poly = std::vector<Scalar>;

// A degree > kMaxDegree can never reach faulhaber_sum (its Bernoulli table stops at 24).
constexpr std::size_t kMaxDegree = 24;

// Forward declarations: classify_walk's G1 (affine exponent) case needs these before their
// definitions further down the file, next to the geometric sum that also uses them.
int rat_bitlen(const CppRat &r);
CppRat rat_pow(CppRat base, std::int64_t e);

// Drop trailing (highest-degree) zero coefficients so the degree stays exact.
void trim(Poly &p) {
    while (p.size() > 1 && scalar_is_zero(p.back()))
        p.pop_back();
}
// r = a + sign*b, coefficient by coefficient (same index = same degree).
std::optional<Poly> poly_add(const Poly &a, const Poly &b, int sign) {
    Poly r(std::max(a.size(), b.size()), scalar_zero()); // room for the higher degree
    for (std::size_t idx = 0; idx < a.size(); ++idx)     // copy a in
        r[idx] = a[idx];
    for (std::size_t idx = 0; idx < b.size(); ++idx) { // add (sign +1) or subtract (sign -1) b
        const auto s = scalar_add(r[idx], b[idx], sign);
        if (!s)
            return std::nullopt;
        r[idx] = *s;
    }
    trim(r);
    return r;
}
// r = a * b. Multiplying two polynomials distributes every term of a over every term of b;
// since x^ia * x^ib = x^(ia+ib), grouping the products by degree IS a convolution of the
// coefficient vectors, so a[ia]*b[ib] accumulates at r[ia+ib]. That is why powers use it too.
//
// See: https://en.wikipedia.org/wiki/Cauchy_product
std::optional<Poly> poly_mul(const Poly &a, const Poly &b) {
    Poly r(a.size() + b.size() - 1, scalar_zero());     // degree(a*b) = degree a + degree b
    for (std::size_t ia = 0; ia < a.size(); ++ia)       // every term of a
        for (std::size_t ib = 0; ib < b.size(); ++ib) { // times every term of b
            const auto m = scalar_mul(a[ia], b[ib]);
            if (!m)
                return std::nullopt;
            const auto s = scalar_add(r[ia + ib], *m, 1); // accumulate at degree ia+ib
            if (!s)
                return std::nullopt;
            r[ia + ib] = *s;
        }
    trim(r);
    return r;
}

// Exact polynomial long division: the quotient a / b, but only when b divides a with no
// remainder (n^2 / n = n). A nonzero remainder means a / b is a rational function, not a
// polynomial, so it returns nullopt. b is trimmed and nonzero (degree >= 1 at the call site).
// See: https://en.wikipedia.org/wiki/Polynomial_long_division
std::optional<Poly> poly_div_exact(Poly a, const Poly &b) {
    trim(a);
    const std::size_t db = b.size() - 1; // divisor degree
    if (a.size() <= db)                  // deg(a) < deg(b): exact only if a is the zero polynomial
        return (a.size() == 1 && scalar_is_zero(a.front()))
                   ? std::optional<Poly>(Poly{scalar_zero()})
                   : std::nullopt;
    Poly q(a.size() - db, scalar_zero());
    for (std::size_t k = q.size(); k-- > 0;) {
        const auto coeff = scalar_div(a[k + db], b[db]); // cancel the current leading term of a
        if (!coeff)
            return std::nullopt;
        q[k] = *coeff;
        for (std::size_t j = 0; j <= db; ++j) { // subtract coeff * x^k * b
            const auto m = scalar_mul(*coeff, b[j]);
            if (!m)
                return std::nullopt;
            const auto s = scalar_add(a[k + j], *m, -1);
            if (!s)
                return std::nullopt;
            a[k + j] = *s;
        }
    }
    trim(a); // what remains below degree db is the remainder
    if (a.size() != 1 || !scalar_is_zero(a[0]))
        return std::nullopt; // nonzero remainder: not a polynomial
    return q;
}

// A Number, named constant, or non-loop Char as a Value, or nullopt (the loop variable or any
// other token).
std::optional<Value> token_value(const Token &tok, std::string_view var) {
    switch (tok.kind) {
    case TokenKind::Number:
        return literal_value(std::get<parser::NumberToken>(tok.data).value);
    case TokenKind::Const:
        return const_value(std::get<parser::ConstToken>(tok.data).id);
    case TokenKind::Char: {
        const char ch = std::get<parser::CharToken>(tok.data).value;
        if (std::string_view(&ch, 1) == var)
            return std::nullopt; // the loop variable is not a constant
        const Value *v = session_vars().get(std::string(1, ch));
        return v ? std::optional<Value>(*v) : std::nullopt;
    }
    default:
        return std::nullopt;
    }
}

// The single inner token span of a group, or nullopt if it is not a one-element open paren.
std::optional<std::span<const Token>> paren_element(const parser::ParenToken &p) {
    if (!p.has_open || p.elements.size() != 1)
        return std::nullopt;
    const auto *elem = std::get_if<std::vector<Token>>(&p.elements[0]);
    return elem ? std::span<const Token>(*elem)
                : std::span<const Token>(&std::get<Token>(p.elements[0]), 1);
}

// A real-arm Value as a double, reusing value.hpp's to_double overloads; nullopt for the
// complex or collection arms.
std::optional<double> real_value(const Value &v) {
    return std::visit(
        [](const auto &x) -> std::optional<double> {
            if constexpr (requires { to_double(x); })
                return to_double(x);
            else
                return std::nullopt;
        },
        v);
}

// Reject a nonlinear argument by comparing successive samples: loose for float noise, tight
// enough to catch a quadratic term.
constexpr double kLinearArgTol = 1e-9;

// The trig argument's frequency k and phase phi as reals, by sampling k*var + phi at var = 0,1,2
// with the calc's own evaluator (which resolves pi and every constant). nullopt if the argument
// is not linear in var or not real, so the trig term then declines to brute. Reuses eval, no
// second token walk.
std::optional<std::pair<double, double>> trig_arg_phi(
    const std::vector<Token> &arg,
    std::string_view var,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const std::vector<Token> rpn = shunting_yard(std::span<const Token>(arg));
    const std::string key(var);
    const Value *prior = session_vars().get(key);
    const std::optional<Value> saved =
        prior != nullptr ? std::optional<Value>(*prior) : std::nullopt;
    std::array<double, 3> s{};
    bool ok = true;
    try {
        for (int m = 0; m < 3; ++m) {
            session_vars().set(key, Value{Rational(m)});
            const auto d = real_value(eval_rpn(rpn, calc, unit));
            if (!d) {
                ok = false;
                break;
            }
            s[static_cast<std::size_t>(m)] = *d;
        }
    } catch (...) {
        ok = false;
    }
    if (saved)
        session_vars().set(key, *saved);
    else
        session_vars().unset(key);
    if (!ok)
        return std::nullopt;
    const double k = s[1] - s[0];
    if (std::abs((s[2] - s[1]) - k) > kLinearArgTol)
        return std::nullopt; // not linear in var
    return std::make_pair(k, s[0]);
}

// One folded value while walking the body: a var-free constant, a polynomial in the loop
// variable, or a geometric term c*r^n. This is the union of what a polynomial-only and a
// geometric-only walk would each track, so the single walk below classifies a body in one pass.
// "Interpret the body over these values instead of over numbers" is abstract interpretation.
// See: https://en.wikipedia.org/wiki/Abstract_interpretation
//      https://en.wikipedia.org/wiki/Geometric_series
struct ClosedTerm {
    enum class Kind : std::uint8_t { Const, Poly, Geo, Trig };
    Kind kind;
    Poly poly;                     // Kind::Poly, low degree first
    Scalar c;                      // the constant (Const), or the multiplier (Geo, Trig)
    Scalar r;                      // the base (Geo)
    bool is_sin = false;           // Trig: sin vs cos
    std::vector<Token> trig_arg{}; // Trig: the argument tokens (k*var + phi), sampled at finalize
};

ClosedTerm ct_const(const Scalar &c) {
    return {ClosedTerm::Kind::Const, {}, c, scalar_zero()};
}

// A Number, named constant, or non-loop Char as a var-free Const term: exactly rational when it
// can be, otherwise a symbol carrying the constant's or variable's identity. Shared by both walks.
std::optional<ClosedTerm> token_term(const Token &tok, std::string_view var) {
    if (tok.kind == TokenKind::Const) {
        const auto id = std::get<parser::ConstToken>(tok.data).id;
        const Value v = const_value(id);
        if (const auto exact = const_coeff(v))
            return ct_const(scalar_rational(*exact)); // a constant that is exactly rational
        if (!std::holds_alternative<double>(v))
            return std::nullopt; // the imaginary unit is a Complex, not a symbol
        return ct_const(scalar_symbol(id));
    }
    const std::optional<Value> v = token_value(tok, var);
    if (!v)
        return std::nullopt;
    if (const auto exact = const_coeff(*v))
        return ct_const(scalar_rational(*exact));
    if (tok.kind == TokenKind::Char && std::holds_alternative<double>(*v)) {
        // Zero is exactly rational, and it has to stay so: every zero test downstream (a divisor,
        // a cancelled coefficient) answers without resolving a symbol.
        if (std::get<double>(*v) == 0.0)
            return ct_const(scalar_rational(CppRat(0)));
        return ct_const(scalar_variable(std::get<parser::CharToken>(tok.data).value));
    }
    return std::nullopt; // BigReal and anything else: decline, brute keeps the precision
}

// A polynomial value, normalized: a degree-0 polynomial folds back to a Const.
ClosedTerm ct_from_poly(Poly p) {
    trim(p);
    if (p.size() == 1)
        return ct_const(p[0]);
    return {ClosedTerm::Kind::Poly, std::move(p), scalar_zero(), scalar_zero()};
}

// c*r^n, normalized: r == 1 is the constant c, r == 0 is degenerate, c == 0 is identically 0.
// The r == 0 decline stays ahead of the c == 0 fold, and it is load-bearing for a narrower
// reason than "the formula would be wrong": geometric_closed at r = 0 reduces to c * 0^a, which
// IS the true sum (0^0 == 1 here, so a range starting at n = 0 gives c, one starting later gives
// 0). What it cannot survive is a negative lower bound: sum_{n=-2}^{2} 0^{n} would compute
// rat_pow(0, -2) = 1/0 and escape as a raw Boost overflow_error instead of the calc's own math
// error, which is what brute raises there. Declining keeps that case on the brute path.
std::optional<ClosedTerm> ct_geo(const Scalar &c, const Scalar &r) {
    if (scalar_is_zero(r))
        return std::nullopt;
    if (scalar_is_zero(c))
        return ct_const(scalar_zero());
    if (scalar_is_rational(r) && r.coeff == 1)
        return ct_const(c);
    return ClosedTerm{ClosedTerm::Kind::Geo, {}, c, r};
}

// c*trig(<arg>), coefficient starts at 1 and is folded in by ct_mul/ct_negate.
ClosedTerm ct_trig(bool is_sin, std::span<const Token> arg) {
    return {
        ClosedTerm::Kind::Trig,
        {},
        scalar_one(),
        scalar_zero(),
        is_sin,
        std::vector<Token>(arg.begin(), arg.end())};
}

// A Const or Poly as a coefficient vector; nullopt for Geo/Trig, which have no polynomial form.
std::optional<Poly> ct_poly_view(const ClosedTerm &t) {
    if (t.kind == ClosedTerm::Kind::Geo || t.kind == ClosedTerm::Kind::Trig)
        return std::nullopt;
    if (t.kind == ClosedTerm::Kind::Const)
        return Poly{t.c};
    return t.poly;
}

ClosedTerm ct_negate(ClosedTerm t) {
    if (t.kind == ClosedTerm::Kind::Poly)
        for (auto &co : t.poly)
            co = scalar_negate_copy(co);
    else
        t.c = scalar_negate_copy(t.c); // Const value, or Geo/Trig multiplier
    return t;
}

// A term's geometric base; a constant's implicit base is 1. So * and / combine bases uniformly.
Scalar ct_base(const ClosedTerm &t) {
    return t.kind == ClosedTerm::Kind::Geo ? t.r : scalar_one();
}

// a + sign*b. A geometric term plus anything is not a single closed term, except a like term:
// two Geo terms with the same ratio combine, c1 r^n +- c2 r^n = (c1 +- c2) r^n (G3). A Scalar's
// rational part is exact and its symbols compare structurally, so equality here is sound, not a
// floating-point smell. Routed through ct_geo so a cancelled coefficient folds to Const(0) rather
// than a zero-coefficient Geo.
std::optional<ClosedTerm> ct_add(const ClosedTerm &a, const ClosedTerm &b, int sign) {
    if (a.kind == ClosedTerm::Kind::Geo && b.kind == ClosedTerm::Kind::Geo &&
        scalar_equal(a.r, b.r)) {
        // scalar_add only declines when unlike symbol sets fail to resolve to a double, which
        // the walk's own terms never do (see unwrap).
        return ct_geo(unwrap(scalar_add(a.c, b.c, sign), "ct_add: unlike geometric scalars"), a.r);
    }
    const auto pa = ct_poly_view(a);
    const auto pb = ct_poly_view(b);
    if (!pa || !pb)
        return std::nullopt;
    auto s = poly_add(*pa, *pb, sign);
    if (!s)
        return std::nullopt;
    return ct_from_poly(std::move(*s));
}

// a * b. A polynomial times a geometric term (n^2 * 2^n) has no single closed form.
std::optional<ClosedTerm> ct_mul(const ClosedTerm &a, const ClosedTerm &b) {
    if (a.kind == ClosedTerm::Kind::Trig || b.kind == ClosedTerm::Kind::Trig) {
        if (a.kind == ClosedTerm::Kind::Trig && b.kind == ClosedTerm::Kind::Const) {
            const auto c = scalar_mul(a.c, b.c);
            if (!c)
                return std::nullopt;
            ClosedTerm t = a;
            t.c = *c;
            return t;
        }
        if (b.kind == ClosedTerm::Kind::Trig && a.kind == ClosedTerm::Kind::Const) {
            const auto c = scalar_mul(b.c, a.c);
            if (!c)
                return std::nullopt;
            ClosedTerm t = b;
            t.c = *c;
            return t;
        }
        return std::nullopt; // trig*trig, trig*poly, trig*geo: no single closed term
    }
    if (a.kind == ClosedTerm::Kind::Geo || b.kind == ClosedTerm::Kind::Geo) {
        if (a.kind == ClosedTerm::Kind::Poly || b.kind == ClosedTerm::Kind::Poly)
            return std::nullopt;
        // (c_a r_a^n)(c_b r_b^n) = (c_a c_b)(r_a r_b)^n.
        const auto c = scalar_mul(a.c, b.c);
        const auto r = scalar_mul(ct_base(a), ct_base(b));
        if (!c || !r)
            return std::nullopt;
        return ct_geo(*c, *r);
    }
    const auto pa = ct_poly_view(a);
    const auto pb = ct_poly_view(b);
    if (!pa || !pb)
        return std::nullopt; // unreachable here (neither is Geo), but keeps the access checked
    auto r = poly_mul(*pa, *pb);
    if (!r)
        return std::nullopt;
    if (r->size() > kMaxDegree + 1)
        return std::nullopt;
    return ct_from_poly(std::move(*r));
}

// a / b. The divisor must be var-free (a Const, scaling) or geometric (Geo/Geo, Const/Geo).
std::optional<ClosedTerm> ct_div(const ClosedTerm &a, const ClosedTerm &b) {
    if (a.kind == ClosedTerm::Kind::Trig || b.kind == ClosedTerm::Kind::Trig) {
        if (a.kind == ClosedTerm::Kind::Trig && b.kind == ClosedTerm::Kind::Const) {
            if (scalar_is_zero(b.c))
                calc_detail::math_error();
            const auto c = scalar_div(a.c, b.c);
            if (!c)
                return std::nullopt;
            ClosedTerm t = a;
            t.c = *c;
            return t;
        }
        return std::nullopt;
    }
    if (b.kind == ClosedTerm::Kind::Poly) {
        // dividing by a polynomial in the loop variable: closed only if it divides evenly
        // (n^2 / n = n). A geometric numerator or a nonzero remainder is not a polynomial.
        const auto pa = ct_poly_view(a);
        if (!pa)
            return std::nullopt;
        auto q = poly_div_exact(*pa, b.poly);
        if (!q)
            return std::nullopt;
        return ct_from_poly(std::move(*q));
    }
    if (scalar_is_zero(b.c))
        calc_detail::math_error(); // var-free zero divisor always errors
    if (b.kind == ClosedTerm::Kind::Const && a.kind == ClosedTerm::Kind::Poly) {
        Poly r = a.poly; // polynomial / constant: scale each coefficient
        for (auto &co : r) {
            const auto q = scalar_div(co, b.c);
            if (!q)
                return std::nullopt;
            co = *q;
        }
        return ct_from_poly(std::move(r));
    }
    if (a.kind == ClosedTerm::Kind::Poly)
        return std::nullopt; // polynomial / geometric
    const auto c = scalar_div(a.c, b.c);
    const auto r = scalar_div(ct_base(a), ct_base(b));
    if (!c || !r)
        return std::nullopt;
    return ct_geo(*c, *r);
}

// Size bound for c^e inside an affine exponent (G1). Mirrors the var-free product's own cap
// (this file's kMaxIterations / iterated_range_too_large): what follows is a single bignum
// operation, and check_deadline() runs *between* operations, so nothing can interrupt it
// mid-flight. Not a memory bound (1 MB even at 8M bits) and not the ratio's construction, which
// is cheap: at -O2 rat_pow costs 0.02s even at 10M bits. What binds is geometric_sum's
// exact -> BigReal conversion, quadratic in the ratio's size: 0.12s at 1M bits, 12s at 10M,
// 112s at 30M. The bound is bit_length(root) * |exponent|, so `2^{1000000n}` needs 2M of it; a
// real body puts the ratio at 2 to 100 bits, so 8M is astronomically more permissive than
// anything a user writes, while past it an error beats a freeze nothing can interrupt.
constexpr std::uint64_t kMaxRatioBits = 8'000'000;

// c^e for a rational e = p/q: the exact q-th root of c raised to the integer power p. nullopt
// only when the root itself does not exist (an irrational magnitude, or an even root of a
// negative c, both handled by calc_detail::exact_rational_root); an e whose result would blow
// past kMaxRatioBits throws instead, per the cap above, naming the operator it was called for.
std::optional<CppRat> affine_pow(const CppRat &c, const CppRat &e, std::string_view op) {
    const BigInt den = boost::multiprecision::denominator(e); // > 0: exact_rational_root's q
    if (den > BigInt(std::numeric_limits<std::int64_t>::max()))
        return std::nullopt; // an absurd root degree; no realistic input reaches this
    const auto root = calc_detail::exact_rational_root(c, den.convert_to<std::int64_t>());
    if (!root)
        return std::nullopt;
    const BigInt e_num = boost::multiprecision::numerator(e);
    if (*root == 0 && e_num < 0)
        return std::nullopt; // 0^negative is a division by zero, not a closed form; brute
                             // raises the calc's own math error for whichever n hits it, if any
    const BigInt mag = boost::multiprecision::abs(e_num);
    const int base_bits = rat_bitlen(*root); // <= 1 iff root is 0, 1, or -1: e^this never grows
    if (base_bits > 1 && BigInt(base_bits) * mag > BigInt(kMaxRatioBits))
        throw CalculatorError(errmsg::iterated_range_too_large(op), ErrorKind::Invalid);
    if (mag > BigInt(std::numeric_limits<std::int64_t>::max()))
        throw CalculatorError(errmsg::iterated_range_too_large(op), ErrorKind::Invalid);
    const auto e_i64 = mag.convert_to<std::int64_t>();
    return rat_pow(*root, e_num < 0 ? -e_i64 : e_i64);
}

// The integer a constant term is, or nullopt for a fraction, a symbol or a term in the variable.
std::optional<BigInt> whole_const(const ClosedTerm &t) {
    if (t.kind != ClosedTerm::Kind::Const || !scalar_is_rational(t.c) ||
        boost::multiprecision::denominator(t.c.coeff) != 1)
        return std::nullopt;
    return boost::multiprecision::numerator(t.c.coeff);
}

// Walk the body RPN, classifying it as a single Const / Poly / Geo term, or nullopt when it is
// none of those (a Call, a variable divisor, a polynomial times a geometric term, etc.).
// Examples: n^2 - 3n -> Poly[0,-3,1]; 2^n -> Geo(1,2); 5 -> Const(5); sin(n) -> nullopt.
// `op` is only carried for the one error this walk can raise (affine_pow's ratio-size cap):
// the same walk serves \sum and \prod, so the message has to name the caller's operator.
std::optional<ClosedTerm>
classify_walk(std::span<const Token> rpn, std::string_view var, std::string_view op) {
    std::vector<ClosedTerm> stack;
    for (const Token &tok : rpn) {
        switch (tok.kind) {
        // A numeric literal, named constant, or non-loop letter is a var-free constant: an exact
        // Rational when it is one, otherwise a symbol (pi, a double-bound variable).
        case TokenKind::Number:
        case TokenKind::Const: {
            auto t = token_term(tok, var);
            if (!t)
                return std::nullopt;
            stack.push_back(std::move(*t));
            break;
        }
        // The bound variable is the polynomial n = [0,1]; any other letter is a loop constant.
        case TokenKind::Char: {
            const char ch = std::get<parser::CharToken>(tok.data).value;
            if (std::string_view(&ch, 1) == var) {
                stack.push_back(ct_from_poly({scalar_zero(), scalar_one()}));
                break;
            }
            auto t = token_term(tok, var);
            if (!t)
                return std::nullopt;
            stack.push_back(std::move(*t));
            break;
        }
        // A group: recurse into its single element and push the sub-body's term.
        case TokenKind::Paren: {
            const auto inner = paren_element(std::get<parser::ParenToken>(tok.data));
            if (!inner)
                return std::nullopt;
            auto sub = classify_walk(shunting_yard(*inner), var, op);
            if (!sub)
                return std::nullopt;
            stack.push_back(std::move(*sub));
            break;
        }
        case TokenKind::Latex: {
            const auto &lx = std::get<parser::LatexToken>(tok.data);
            if (lx.kind == LatexKind::Pow) {
                auto base_opt = classify_walk(shunting_yard(lx.left), var, op);
                if (!base_opt)
                    return std::nullopt;
                const ClosedTerm base = std::move(*base_opt); // bind once, past the null check
                const auto exp = classify_walk(shunting_yard(lx.right), var, op);
                if (!exp)
                    return std::nullopt;
                // A constant exponent is read as a rational only, so a symbol there would be
                // dropped: n^{pi} read as n^1. The affine branch below resolves its symbols
                // instead of dropping them, so it needs no such guard.
                if (exp->kind == ClosedTerm::Kind::Const && !scalar_is_rational(exp->c))
                    return std::nullopt;
                if (exp->kind == ClosedTerm::Kind::Const) {
                    // base ^ (integer constant): a polynomial power by repeated convolution
                    // (n^2 = [0,1] convolved with itself), up to kMaxDegree. A Geo base
                    // folds the same way (G2): ct_mul already combines two Geo terms into one
                    // ((c_a r_a^n)(c_b r_b^n) = (c_a c_b)(r_a r_b)^n), so the loop below lands on
                    // (c r^n)^k = c^k (r^k)^n without any extra case.
                    if (boost::multiprecision::denominator(exp->c.coeff) != 1)
                        return std::nullopt;
                    const BigInt num = boost::multiprecision::numerator(exp->c.coeff);
                    const bool neg = num < 0;
                    // A negative exponent closes for a Const base (reciprocal) or a Geo base
                    // (G2: 1/(c r^n) = (1/c)(1/r)^n, still geometric); a Poly base to a negative
                    // power (n^{-2}) is not a polynomial.
                    if (neg && base.kind != ClosedTerm::Kind::Const &&
                        base.kind != ClosedTerm::Kind::Geo)
                        return std::nullopt;
                    const BigInt mag = neg ? -num : num;
                    ClosedTerm acc = ct_const(scalar_one());
                    if (mag > static_cast<std::int64_t>(kMaxDegree)) {
                        // A whole constant has no degree, only the integers' own bound (2^{64}),
                        // which reads no base under 2.
                        const auto whole = whole_const(base);
                        if (!whole || boost::multiprecision::abs(*whole) < 2)
                            return std::nullopt;
                        const auto power = calc_detail::power_within_int_bound(*whole, mag);
                        if (!power)
                            return std::nullopt;
                        acc = ct_const(scalar_rational(CppRat(*power)));
                    } else {
                        const auto ex = static_cast<std::int64_t>(mag);
                        for (std::int64_t p = 0; p < ex; ++p) {
                            auto m = ct_mul(acc, base);
                            if (!m)
                                return std::nullopt;
                            acc = std::move(*m);
                        }
                    }
                    if (neg) {
                        auto inv = ct_div(ct_const(scalar_one()), acc);
                        if (!inv)
                            return std::nullopt;
                        acc = std::move(*inv);
                    }
                    stack.push_back(std::move(acc));
                } else if (
                    base.kind == ClosedTerm::Kind::Const && exp->kind == ClosedTerm::Kind::Poly &&
                    exp->poly.size() == 2) {
                    // constant ^ (a n + b): c^(a n + b) = c^b * (c^a)^n, still geometric, with
                    // ratio c^a and coefficient c^b (G1). The bare variable of Task 2 is the
                    // a=1, b=0 case; degree >= 2 falls to the final else below and keeps
                    // declining (2^{n^2} has no closed form).
                    // affine_pow needs an exact base and exponent; a symbol on either side takes
                    // the numeric path instead, which resolves it to a double.
                    Scalar ratio;
                    Scalar coeff;
                    if (scalar_is_rational(base.c) && scalar_is_rational(exp->poly[0]) &&
                        scalar_is_rational(exp->poly[1])) {
                        const auto r = affine_pow(base.c.coeff, exp->poly[1].coeff, op);
                        const auto c0 = affine_pow(base.c.coeff, exp->poly[0].coeff, op);
                        if (!r || !c0)
                            return std::nullopt;
                        ratio = scalar_rational(*r);
                        coeff = scalar_rational(*c0);
                    } else {
                        const auto bv = scalar_eval(base.c);
                        const auto e1 = scalar_eval(exp->poly[1]);
                        const auto e0 = scalar_eval(exp->poly[0]);
                        if (!bv || !e1 || !e0)
                            return std::nullopt;
                        ratio.real = std::pow(*bv, *e1);
                        coeff.real = std::pow(*bv, *e0);
                        // An overflowed ratio makes the closed form inf/inf; brute still answers.
                        if (!std::isfinite(ratio.real) || !std::isfinite(coeff.real))
                            return std::nullopt;
                    }
                    auto g = ct_geo(coeff, ratio);
                    if (!g)
                        return std::nullopt;
                    stack.push_back(std::move(*g));
                } else {
                    return std::nullopt;
                }
            } else if (lx.kind == LatexKind::Frac) {
                auto n = classify_walk(shunting_yard(lx.left), var, op);
                auto d = classify_walk(shunting_yard(lx.right), var, op);
                if (!n || !d)
                    return std::nullopt;
                auto q = ct_div(*n, *d);
                if (!q)
                    return std::nullopt;
                stack.push_back(std::move(*q));
            } else {
                return std::nullopt; // Root / Log / Subscript / Sum / Prod
            }
            break;
        }
        // Operators pop their operand terms and combine them.
        case TokenKind::Op: {
            const OpId id = std::get<parser::OpToken>(tok.data).op_id;
            if (id == OpId::Negate) {
                if (stack.empty())
                    return std::nullopt;
                stack.back() = ct_negate(std::move(stack.back()));
                break;
            }
            if (id == OpId::Fact) {
                if (stack.empty())
                    return std::nullopt;
                const auto whole = whole_const(stack.back());
                const auto n = whole ? tcalc::int64_of(*whole) : std::nullopt;
                const auto f = n ? calc_detail::factorial_within(*n) : std::nullopt;
                if (!f)
                    return std::nullopt;
                stack.back() = ct_const(scalar_rational(CppRat(*f)));
                break;
            }
            if (stack.size() < 2)
                return std::nullopt;
            ClosedTerm b = std::move(stack.back());
            stack.pop_back();
            ClosedTerm a = std::move(stack.back());
            stack.pop_back();
            std::optional<ClosedTerm> out;
            if (id == OpId::Add)
                out = ct_add(a, b, 1);
            else if (id == OpId::Sub)
                out = ct_add(a, b, -1);
            else if (id == OpId::Mul)
                out = ct_mul(a, b);
            else if (id == OpId::Div)
                out = ct_div(a, b);
            else
                return std::nullopt; // ^, !, ... : not closed here
            if (!out)
                return std::nullopt;
            stack.push_back(std::move(*out));
            break;
        }
        case TokenKind::Call: {
            const auto &call = std::get<parser::CallToken>(tok.data);
            const bool is_sin = call.op_id == OpId::Sin;
            if ((!is_sin && call.op_id != OpId::Cos) || call.args.size() != 1)
                return std::nullopt;
            // Store the raw argument tokens; trig_sum reads k and phi from them by sampling with
            // the real evaluator, so a pi-based argument works. Owned copy: a span would dangle.
            stack.push_back(ct_trig(is_sin, parser::element_tokens(call.args[0])));
            break;
        }
        default:
            return std::nullopt;
        }
    }
    if (stack.size() != 1)
        return std::nullopt;
    return std::move(stack.back());
}

// Bits to write the larger of |numerator|, |denominator| of a nonzero rational.
int rat_bitlen(const CppRat &r) {
    const BigInt num = boost::multiprecision::abs(boost::multiprecision::numerator(r));
    const BigInt den = boost::multiprecision::denominator(r); // always > 0
    const int nb = num == 0 ? 1 : static_cast<int>(boost::multiprecision::msb(num)) + 1;
    const int db = static_cast<int>(boost::multiprecision::msb(den)) + 1; // msb(1) == 0
    return std::max(nb, db);
}

// r^e in exact rational by binary exponentiation. Only reached with a small |e| (gated by the
// caller), so the intermediate bignums stay tiny.
CppRat rat_pow(CppRat base, std::int64_t e) {
    if (e < 0)
        return CppRat(1) / rat_pow(base, -e);
    CppRat acc = 1;
    while (e > 0) {
        if (e & 1)
            acc *= base;
        base *= base;
        e >>= 1;
    }
    return acc;
}

// base^e in BigReal by binary exponentiation: O(log e) fixed-precision multiplies, matching the
// representation brute lands in once r^n overflows int64. A double would give inf for r > 1.
BigReal big_pow(BigReal base, const BigInt &e) {
    BigInt q = boost::multiprecision::abs(e);
    BigReal acc = 1;
    while (q > 0) {
        check_deadline(); // a large exponent makes each squaring a real fixed-precision multiply
        if (boost::multiprecision::bit_test(q, 0))
            acc *= base;
        base *= base;
        q >>= 1;
    }
    return e < 0 ? tcalc::checked_div(BigReal(1), acc) : acc;
}

// Below this many bits the result plausibly fits int64, so the sum is computed exactly; past
// it the exact numerator is as big as brute's, so it switches to BigReal instead.
constexpr std::uint64_t kExactPowerBits = 62;

// sum_{n=a}^{b} c*r^n given the end powers r_a = r^a, r_b = r^b. Used by the real geometric sum
// (CppRat/BigReal). r*r_b is r^(b+1) from the power already built.
template <class T> T geometric_closed(const T &c, const T &r, const T &r_a, const T &r_b) {
    if constexpr (std::is_same_v<T, BigReal>) {
        return tcalc::checked_div(c * (r * r_b - r_a), r - BigReal(1));
    }
    return c * (r * r_b - r_a) / (r - T(1));
}

// Sum_{n=a}^{b} c * r^n for a matched geometric term (r != 0, 1; a <= b guaranteed by the caller).
Value geometric_sum_exact(const CppRat &c, const CppRat &r, const BigInt &a, const BigInt &b) {
    // Sum_{n=a}^{b} c r^n = c (r*r^b - r^a) / (r - 1). Compute exact only while the largest power
    // stays a small bignum that plausibly fits int64; past that, a giant exact numerator would be
    // as slow as brute, so fall to BigReal (never double: r^b would be inf for r > 1) and match
    // brute's 50-digit overflow representation.
    const BigInt max_exp =
        std::max(BigInt(boost::multiprecision::abs(a)), BigInt(boost::multiprecision::abs(b)));
    const bool exact = max_exp * rat_bitlen(r) <= kExactPowerBits;
    if (exact) {
        // Both ends are within kExactPowerBits, so both are int64.
        const auto ea = unwrap(tcalc::int64_of(a), "geometric_sum_exact: an end past int64");
        const auto eb = unwrap(tcalc::int64_of(b), "geometric_sum_exact: an end past int64");
        return value_from_big_rational(geometric_closed(c, r, rat_pow(r, ea), rat_pow(r, eb)));
    }
    const BigReal br = cpp_rat_to_big(r);
    return Value{geometric_closed(cpp_rat_to_big(c), br, big_pow(br, a), big_pow(br, b))};
}

// sum_{n=a}^{b} c*r^n with an irrational ratio: the closed form divides by r-1, which is a sum
// and has no symbolic form, so the ratio is resolved to a double first. One pow per end point,
// against brute's one multiply per term.
// The exact core computed the coefficient's rational part; its symbols factor out of the sum, so
// they resolve once here. Through apply, not a bare multiply: `exact` may be Rational, double or
// BigReal, and only apply lands the product in the arm brute would have reached.
Value with_symbols(
    const Value &exact, const Scalar &c, const Calculator &calc, Calculator::AngleUnit unit) {
    if (scalar_is_rational(c))
        return exact;
    const double factor =
        unwrap(scalar_eval(scalar_symbols_of(c)), "with_symbols: unresolvable symbol");
    return apply(calc, OpId::Mul, {exact, Value{factor}}, unit);
}

std::optional<Value> geometric_sum_real(
    const Scalar &c,
    const Scalar &r,
    const BigInt &a,
    const BigInt &b,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const auto rv = scalar_eval(r);
    const auto cv = scalar_eval(c);
    if (!rv || !cv || *rv == 1.0)
        return std::nullopt;
    // The end powers through Pow, which reads the exponent as an integer: a double one past 2^53
    // makes (-1)^{10^{19}+1} even. A power past double's range is inf, as std::pow gave it.
    const Value ratio{*rv};
    const auto power = [&](const BigInt &e) {
        return unwrap(
            real_value(apply(calc, OpId::Pow, {ratio, tcalc::to_value(e)}, unit)),
            "geometric_sum_real: a whole power with no real value");
    };
    return Value{geometric_closed(*cv, *rv, power(a), power(b))};
}

// The argument in half turns: turns[i] is the coefficient of n^i for i >= 1, all exact. The
// constant term is separate because it does not have to be exact for the summand to repeat: it
// only shifts the phase. When it is exact too the whole sum can be.
struct PeriodicArg {
    std::vector<CppRat>
        turns; // index 0 is the coefficient of n^1, in the form periodic_reduced uses
    std::optional<CppRat> phase_turns;
    double phase_real = 0.0; // radians; used only when phase_turns is nullopt
    std::int64_t period = 0; // 2Q, Q the common denominator of turns
};

// A period past this many terms would cost more than the brute loop it replaces, and anything a
// user writes is far below it. Also keeps 2Q and its square inside int64 by a wide margin.
constexpr std::int64_t kMaxPeriod = 4096;

std::optional<PeriodicArg> periodic_arg(
    const std::vector<Token> &arg,
    std::string_view var,
    std::string_view op,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const auto term = classify_walk(shunting_yard(std::span<const Token>(arg)), var, op);
    if (!term)
        return std::nullopt;
    // Const declines here (trig_sum's zero slope has it); Geo/Trig are not a
    // polynomial in the loop variable. ct_from_poly never folds down to a size-1 Poly, so what's
    // left always has a var-dependent term, i.e. coeffs.size() >= 2.
    if (term->kind != ClosedTerm::Kind::Poly)
        return std::nullopt;
    const Poly &coeffs = term->poly;
    PeriodicArg out;
    // The summand repeats every 2Q terms, Q being the common denominator of the coefficients in
    // half turns: each (n+q)^i - n^i carries a factor q, so the increment is a whole number of
    // turns. Nothing here depends on the degree. Folded into the same pass that builds turns,
    // since Q only needs each coefficient's (int64) denominator, not its CppRat form.
    std::int64_t q = 1;
    for (std::size_t i = 1; i < coeffs.size(); ++i) {
        const auto t = scalar_half_turns(coeffs[i], calc, unit);
        if (!t)
            return std::nullopt; // one non-rational coefficient and nothing repeats
        // A denominator past int64 is past the cap too (sin(n/10^{20}) in degrees).
        const auto den = tcalc::int64_of(BigInt(boost::multiprecision::denominator(*t)));
        if (!den)
            return std::nullopt;
        const std::int64_t d = *den;
        const std::int64_t g = std::gcd(q, d);
        if (q / g > kMaxPeriod / d)
            return std::nullopt; // the lcm would exceed the cap
        q = q / g * d;
        out.turns.push_back(*t);
    }
    if (const auto p = scalar_half_turns(coeffs[0], calc, unit)) {
        out.phase_turns = *p;
    } else {
        // The sampled value is in `unit`, but sum_periodic_terms combines it with an already-radian
        // angle and calls sin/cos as RAD, so it has to become radians here rather than staying
        // in whatever unit it was sampled in.
        const double phase = unwrap(scalar_eval(coeffs[0]), "periodic_arg: unresolvable phase");
        out.phase_real = calc.angle_to_radians(phase, unit);
    }
    if (q > kMaxPeriod / 2)
        return std::nullopt; // the per-step cap above is looser than this; a q just under it
                             // (e.g. 2049) still fails here
    out.period = 2 * q;
    return out;
}

// T(n) reduced modulo two turns, so a lookup sees one period and the double conversion below
// stays small however large n was. nullopt when the reduced fraction overflows int64: the period
// cap bounds the turns' denominators, but not the phase's, which can be any int64 denominator on
// its own and still blow past int64 once combined with a turn.
std::optional<Rational> periodic_reduced(const PeriodicArg &arg, const BigInt &n) {
    CppRat total = arg.phase_turns.value_or(CppRat(0));
    CppRat power = 1;
    for (const CppRat &t : arg.turns) {
        power *= CppRat(n);
        total += t * power;
    }
    // cpp_rational has no floor, so shift into [0, two_den) with the standard (a % m + m) % m
    // idiom instead.
    const BigInt den = boost::multiprecision::denominator(total);
    const BigInt two_den = 2 * den;
    const BigInt rem = ((boost::multiprecision::numerator(total) % two_den) + two_den) % two_den;
    return to_rational(value_from_big_rational(CppRat(rem, den)));
}

// A reduced t as a sign and a key in [0, 1/2], where sine and cosine are both non-negative, so a
// key names one magnitude and two terms are exact opposites exactly when they share a key and
// differ in sign. Every intermediate stays inside the denominator the reduction already fitted
// into int64, so none of this can overflow.
std::pair<Rational, int> canonical_half_turn(bool is_sin, const Rational &t) {
    const std::int64_t den = t.denominator();
    std::int64_t num = t.numerator(); // the reduction leaves 0 <= num < 2*den
    int sign = 1;
    if (is_sin && num >= den) { // sin(pi(u+1)) = -sin(pi u)
        num -= den;
        sign = -1;
    } else if (!is_sin && num > den) { // cos(pi(2-u)) = cos(pi u)
        num = den - (num - den);
    }
    if (num > den - num) { // sin(pi(1-u)) = sin(pi u), cos(pi(1-u)) = -cos(pi u)
        num = den - num;
        if (!is_sin)
            sign = -sign;
    }
    return {Rational(num, den), sign};
}

// A folded value that survived cancellation, and how many times it occurred.
struct ResidualTerm {
    Rational key;
    std::int64_t count;
};

// Sum the term at n = start .. start+count-1. nullopt if any reduction overflows int64. Shared by
// periodic_trig_sum's period loop (start = 0) and its tail loop (start = a) below: same
// accumulation, different range.
//
// Exact terms add exactly. The rest are collected by canonical key rather than folded on sight,
// so a pair like sin(60 deg) and sin(240 deg) cancels as a pair of integers. Folding first would
// leave the rounding residue of two doubles instead, which is what made a period whose irrational
// parts sum to zero come out at 1e-16.
std::optional<Value> sum_periodic_terms(
    const PeriodicArg &arg,
    bool is_sin,
    const BigInt &start,
    std::uint64_t count,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const auto fn = is_sin ? Calculator::TrigFn::Sin : Calculator::TrigFn::Cos;
    Value total{Rational(0)};
    std::vector<ResidualTerm> residual;
    for (std::uint64_t i = 0; i < count; ++i) {
        const auto t = periodic_reduced(arg, start + i);
        if (!t)
            return std::nullopt;
        if (!arg.phase_turns) {
            // An inexact phase has no table entry and no exact opposite to pair with, so there is
            // nothing to cancel and the term folds here. pi*t is already radians, and phase_real
            // was converted to radians when it was sampled (periodic_arg), so both terms are in
            // the same unit before the hardcoded RAD.
            const double angle =
                boost::math::constants::pi<double>() * t->to_double() + arg.phase_real;
            const double v = is_sin ? calc.sin(angle, Calculator::AngleUnit::RAD)
                                    : calc.cos(angle, Calculator::AngleUnit::RAD);
            total = apply(calc, OpId::Add, {total, Value{v}}, unit);
            continue;
        }
        if (const auto exact = calc.exact_half_turns(fn, *t)) {
            total = apply(calc, OpId::Add, {total, Value{*exact}}, unit);
            continue;
        }
        const auto [key, sign] = canonical_half_turn(is_sin, *t);
        const auto at =
            std::find_if(residual.begin(), residual.end(), [&key](const ResidualTerm &r) {
                return r.key == key;
            });
        if (at == residual.end())
            residual.push_back({key, sign});
        else
            at->count += sign;
    }
    // Only what survived cancellation is folded, once per key and scaled by its multiplicity.
    for (const ResidualTerm &r : residual) {
        if (r.count == 0)
            continue;
        const double v = calc.real_half_turns(fn, r.key) * static_cast<double>(r.count);
        total = apply(calc, OpId::Add, {total, Value{v}}, unit);
    }
    return total;
}

// count = whole periods * one period + a tail. Every term of a whole period is the same set of
// values, so the period is summed once.
std::optional<Value> periodic_trig_sum(
    const ClosedTerm &t,
    std::string_view var,
    std::string_view op,
    const BigInt &a,
    const BigInt &b,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const auto arg = periodic_arg(t.trig_arg, var, op, calc, unit);
    if (!arg)
        return std::nullopt;
    const auto period = static_cast<std::uint64_t>(arg->period);
    const auto [whole, rem] = calc_detail::trunc_div(BigInt(b - a + 1), BigInt(period));
    // Below the period, which kMaxPeriod keeps small.
    const auto tail = static_cast<std::uint64_t>(
        unwrap(tcalc::int64_of(rem), "periodic_trig_sum: a tail past int64"));
    // T(n+period) - T(n) is a whole number of turns (see periodic_arg above), so the summand
    // repeats every `period` terms and any `period` consecutive terms sum to the same value:
    // start at 0, not a, so the period's indices stay small. Skipped when whole == 0: the
    // multiply below would discard it anyway, so there is nothing to pay for.
    Value period_sum{Rational(0)};
    if (whole != 0) {
        const auto s = sum_periodic_terms(*arg, t.is_sin, BigInt(0), period, calc, unit);
        if (!s)
            return std::nullopt;
        period_sum = *s;
    }
    Value total = apply(calc, OpId::Mul, {period_sum, tcalc::to_value(whole)}, unit);
    // When whole != 0 every residue was already exercised, checked, by the period sum above, so a
    // tail value cannot newly fail here; but when whole == 0 that sum was skipped and these are
    // the first calls for their residues, so the check stays live rather than assuming safety the
    // skip no longer earns.
    if (tail != 0) {
        const auto s = sum_periodic_terms(*arg, t.is_sin, a, tail, calc, unit);
        if (!s)
            return std::nullopt;
        total = apply(calc, OpId::Add, {total, *s}, unit);
    }
    // with_symbols only factors in the symbolic part; per its own contract (see above), the
    // caller must already have multiplied in the coefficient's rational part, same as the
    // geometric branch does by passing term->c.coeff into geometric_sum_exact.
    total = apply(calc, OpId::Mul, {total, value_from_big_rational(t.c.coeff)}, unit);
    return with_symbols(total, t.c, calc, unit);
}

// k is treated as (near) a multiple of a full turn (body constant over integer n) when
// sin(k/2) lands within this of 0; then sum = count * c * trig(phi). Loose enough to catch
// k = 2*pi evaluated in floating point, tight enough not to swallow a genuine small frequency.
constexpr double kTrigDegenerateEps = 1e-9;

Value angle_sum(
    bool is_sin,
    const Value &sin_a,
    const Value &cos_a,
    const Value &sin_b,
    const Value &cos_b,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const auto product = [&](const Value &x, const Value &y) {
        return apply(calc, OpId::Mul, {x, y}, unit);
    };
    if (is_sin)
        return apply(calc, OpId::Add, {product(sin_a, cos_b), product(cos_a, sin_b)}, unit);
    return apply(calc, OpId::Sub, {product(cos_a, cos_b), product(sin_a, sin_b)}, unit);
}

/// The whole part takes an integer angle's exact reduction: BigReal would round the fraction of
/// an angle past its 73 digits ((10^{400}+1)/2).
Value exact_angle_trig(
    bool is_sin, const CppRat &q, const Calculator &calc, Calculator::AngleUnit unit) {
    // Near a zero the split's two halves cancel, so an angle a double holds is read as it is.
    const Value angle = value_from_big_rational(q);
    if (const auto *r = std::get_if<Rational>(&angle); r != nullptr && double_holds(*r))
        return apply(calc, is_sin ? OpId::Sin : OpId::Cos, {angle}, unit);
    const BigInt whole =
        calc_detail::trunc_div(
            boost::multiprecision::numerator(q), boost::multiprecision::denominator(q))
            .quot;
    const Value m = tcalc::to_value(whole);
    const Value sin_m = apply(calc, OpId::Sin, {m}, unit);
    const CppRat frac = q - CppRat(whole);
    // The fraction's trig in double would cut a BigReal whole part's digits at the 16th.
    const Value f = std::holds_alternative<BigReal>(sin_m) ? Value{cpp_rat_to_big(frac)}
                                                           : value_from_big_rational(frac);
    return angle_sum(
        is_sin,
        sin_m,
        apply(calc, OpId::Cos, {m}, unit),
        apply(calc, OpId::Sin, {f}, unit),
        apply(calc, OpId::Cos, {f}, unit),
        calc,
        unit);
}

/// A symbolic phase joins by the angle-sum identity, since nothing multiplies it by the range.
Value trig_at(
    bool is_sin,
    const CppRat &q,
    const Scalar &phi,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    if (scalar_is_rational(phi))
        return exact_angle_trig(is_sin, q + phi.coeff, calc, unit);
    const Value p{unwrap(scalar_eval(phi), "trig_at: unresolvable phase")};
    return angle_sum(
        is_sin,
        exact_angle_trig(true, q, calc, unit),
        exact_angle_trig(false, q, calc, unit),
        apply(calc, OpId::Sin, {p}, unit),
        apply(calc, OpId::Cos, {p}, unit),
        calc,
        unit);
}

/// The Dirichlet product of trig_sum below with every angle exact, so a limit of any size gives it.
Value exact_slope_trig_sum(
    const ClosedTerm &t,
    const CppRat &k,
    const Scalar &phi,
    const BigInt &a,
    const BigInt &b,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const BigInt count = b - a + 1;
    // A slope of whole turns leaves the constant body: sin(k/2) is 0, and only an exact count of
    // half turns says so (sin(180) in degrees reads as 1.2e-16).
    const auto turns = scalar_half_turns(scalar_rational(k), calc, unit);
    Value total;
    if (turns && boost::multiprecision::denominator(CppRat(*turns / 2)) == 1) {
        total = apply(
            calc,
            OpId::Mul,
            {tcalc::to_value(count), trig_at(t.is_sin, CppRat(0), phi, calc, unit)},
            unit);
    } else {
        const Value factor = apply(
            calc,
            OpId::Div,
            {exact_angle_trig(true, k * CppRat(count) / 2, calc, unit),
             exact_angle_trig(true, k / 2, calc, unit)},
            unit);
        total = apply(
            calc,
            OpId::Mul,
            {factor, trig_at(t.is_sin, k * CppRat(BigInt(a + b)) / 2, phi, calc, unit)},
            unit);
    }
    total = apply(calc, OpId::Mul, {total, value_from_big_rational(t.c.coeff)}, unit);
    return with_symbols(total, t.c, calc, unit);
}

// sum_{n=a}^{b} c*trig(k*n + phi) via the real Dirichlet product form:
//   c * sin(k*count/2)/sin(k/2) * {sin,cos}(k*(a+b)/2 + phi),  count = b - a + 1.
// A rational slope (the argument read as a polynomial, as periodic_arg reads it) takes the exact
// form above. Any other is sampled as a double (sqrt(2)*n): k and phi go through the calc's own
// sin/cos so the angle unit matches brute, and nullopt declines to brute.
// See: https://en.wikipedia.org/wiki/List_of_trigonometric_identities#Sums
std::optional<Value> trig_sum(
    const ClosedTerm &t,
    std::string_view var,
    std::string_view op,
    const BigInt &a,
    const BigInt &b,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const auto arg = classify_walk(shunting_yard(std::span<const Token>(t.trig_arg)), var, op);
    if (arg && arg->kind == ClosedTerm::Kind::Const)
        return exact_slope_trig_sum(t, CppRat(0), arg->c, a, b, calc, unit);
    if (arg && arg->kind == ClosedTerm::Kind::Poly && arg->poly.size() == 2 &&
        scalar_is_rational(arg->poly[1]))
        return exact_slope_trig_sum(t, arg->poly[1].coeff, arg->poly[0], a, b, calc, unit);
    const auto kphi = trig_arg_phi(t.trig_arg, var, calc, unit);
    if (!kphi)
        return std::nullopt;
    // A sampled slope rounds k*n as the limits grow; past int64 that is the multiprecision mode's.
    const auto lo = tcalc::int64_of(a);
    const auto hi = tcalc::int64_of(b);
    if (!lo || !hi)
        throw CalculatorError(std::string(errmsg::kNeedsMultiprecision));
    const double c = unwrap(scalar_eval(t.c), "trig_sum: unresolvable coefficient");
    const double k = kphi->first;
    const double phi = kphi->second;
    // double subtraction, so b - a + 1 cannot overflow int64 at extreme bounds
    const double count = to_double(*hi) - to_double(*lo) + 1.0;
    const double half = calc.sin(k / 2.0, unit); // sin(k/2)
    if (std::abs(half) < kTrigDegenerateEps) {
        // k is (near) 0 / a full turn: the body is the constant trig(phi).
        const double body = t.is_sin ? calc.sin(phi, unit) : calc.cos(phi, unit);
        return Value{count * c * body};
    }
    const double factor = calc.sin(k * count / 2.0, unit) / half;
    const double mid = k * (to_double(*lo) + to_double(*hi)) / 2.0 + phi;
    const double outer = t.is_sin ? calc.sin(mid, unit) : calc.cos(mid, unit);
    return Value{c * factor * outer};
}

} // namespace

std::optional<Scalar> scalar_of_tokens(std::span<const Token> rpn) {
    // With no bound variable nothing can become a Poly, so the affine-exponent branch that
    // raises the ratio-size error is unreachable and the operator name it would print is dead.
    const auto term = classify_walk(rpn, "", "Sum");
    if (!term || term->kind != ClosedTerm::Kind::Const)
        return std::nullopt;
    return term->c;
}

std::optional<CppRat>
scalar_half_turns(const Scalar &s, const Calculator &c, Calculator::AngleUnit unit) {
    if (unit == Calculator::AngleUnit::RAD) {
        // A plain rational is a count of radians; the only one that is also an exact count of
        // half turns is zero.
        if (scalar_is_rational(s))
            return s.coeff == 0 ? std::optional<CppRat>(CppRat(0)) : std::nullopt;
        // Otherwise pi to the first power and nothing else: then the coefficient counts half
        // turns.
        if (s.n_syms != 1 || s.real != 1.0 || s.syms[0].exp != 1 ||
            s.syms[0].id != const_sym(consts::ConstId::Pi))
            return std::nullopt;
        return s.coeff;
    }
    if (!scalar_is_rational(s))
        return std::nullopt;
    // The coefficient times one degree or grad in half turns, so no int64 read cuts a large one.
    const Rational one = unwrap(c.half_turns(Rational(1), unit), "scalar_half_turns: no unit");
    return s.coeff * CppRat(one.numerator(), one.denominator());
}

std::optional<Value> try_closed_form(
    LatexKind kind,
    std::span<const Token> rpn,
    std::string_view var,
    const BigInt &first,
    const BigInt &last,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const std::string_view op = kind == LatexKind::Prod ? "Product" : "Sum";
    const auto term = classify_walk(rpn, var, op);
    if (kind == LatexKind::Sum) {
        // A single closed term: Faulhaber for a polynomial (constant included), the geometric
        // formula for c*r^n. Anything else declines, and the caller brute-forces.
        if (!term)
            return std::nullopt;
        if (term->kind == ClosedTerm::Kind::Geo) {
            // A symbol in the ratio cannot factor out of the sum, so the whole term goes numeric.
            if (!scalar_is_rational(term->r))
                return geometric_sum_real(term->c, term->r, first, last, calc, unit);
            // The ratio drives the exact formula; the coefficient's symbols factor out of the
            // sum, so they are resolved once and applied to the finished value.
            const Value exact = geometric_sum_exact(term->c.coeff, term->r.coeff, first, last);
            return with_symbols(exact, term->c, calc, unit);
        }
        if (term->kind == ClosedTerm::Kind::Trig) {
            if (auto periodic = periodic_trig_sum(*term, var, op, first, last, calc, unit))
                return periodic;
            return trig_sum(*term, var, op, first, last, calc, unit);
        }
        const std::vector<Scalar> coeffs =
            term->kind == ClosedTerm::Kind::Const ? std::vector<Scalar>{term->c} : term->poly;
        // Like symbols add exactly, so they cancel before any double; unlike ones add as values,
        // since one double would overflow where a rational part passes its range
        // (\sum_{n=1}^{10^{400}} (π*n+1)).
        std::vector<Scalar> parts;
        for (std::size_t i = 0; i < coeffs.size(); ++i) {
            std::vector<CppRat> one(i + 1);
            one[i] = coeffs[i].coeff;
            Scalar part = coeffs[i];
            part.coeff = faulhaber_sum(one, first, last);
            const auto like = std::ranges::find_if(
                parts, [&](const Scalar &p) { return scalar_same_symbols(p, part); });
            if (like == parts.end())
                parts.push_back(part);
            else
                like->coeff += part.coeff;
        }
        const auto value = [&](const Scalar &part) {
            return with_symbols(value_from_big_rational(part.coeff), part, calc, unit);
        };
        Value total = value(parts.front());
        for (std::size_t i = 1; i < parts.size(); ++i)
            total = apply(calc, OpId::Add, {total, value(parts[i])}, unit);
        return total;
    }
    // Prod: a var-free (constant) body closes to c^(last-first+1); a geometric one closes too,
    // since exponents add across a product: c*r^n multiplied over the range is c^count * r^E,
    // E = sum_{n=a}^{b} n. Neither r == 0 nor r == 1 reaches here: ct_geo declines a zero ratio
    // and folds r == 1 into a Const.
    if (!term || (term->kind != ClosedTerm::Kind::Const && term->kind != ClosedTerm::Kind::Geo))
        return std::nullopt;
    if (!scalar_is_rational(term->c))
        return std::nullopt; // both branches raise the base to count; a symbol must not be
    if (term->kind == ClosedTerm::Kind::Geo) {
        if (!scalar_is_rational(term->r))
            return std::nullopt; // the ratio feeds an exact Pow; a symbol must not
        // count feeds a Pow exponent, an int64 Value, so past it the range is too large; a range
        // straddling zero can telescope E (below) to near 0 while count stays huge.
        const auto count = tcalc::int64_of(BigInt(last - first + 1));
        if (!count)
            throw CalculatorError(errmsg::iterated_range_too_large("Product"), ErrorKind::Invalid);
        // E is exactly what P1's polynomial closed form already computes. It is quadratic in the
        // range, so it overflows int64 long before first/last do; faulhaber_sum computes it in
        // exact CppRat, so nothing overflows on the way there -- the check belongs at conversion.
        const CppRat exp_sum = faulhaber_sum({CppRat(0), CppRat(1)}, first, last);
        const BigInt exp_num = boost::multiprecision::numerator(exp_sum); // denominator is 1
        const auto e = tcalc::int64_of(exp_num);
        if (!e)
            throw CalculatorError(errmsg::iterated_range_too_large("Product"), ErrorKind::Invalid);
        // Built from the calculator's own ops -- the same ones the brute loop itself uses -- so
        // the result lands in whatever arm (Rational/double/BigReal) brute would have, by
        // construction, not by a second hand-matched exactness threshold.
        const Value pow_c =
            apply(calc, OpId::Pow, {value_from_big_rational(term->c.coeff), Value{*count}}, unit);
        const Value pow_r =
            apply(calc, OpId::Pow, {value_from_big_rational(term->r.coeff), Value{*e}}, unit);
        return apply(calc, OpId::Mul, {pow_c, pow_r}, unit);
    }
    const BigInt count = last - first + 1;
    if (count > kMaxIterations)
        throw CalculatorError(errmsg::iterated_range_too_large("Product"), ErrorKind::Invalid);
    // The calculator's own Pow, as above: it leaves the integers at their bound, where an exact
    // power of a long constant (1e4000) would run for minutes.
    return apply(
        calc, OpId::Pow, {value_from_big_rational(term->c.coeff), tcalc::to_value(count)}, unit);
}

} // namespace tcalc::eval
