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
#include <map>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <boost/math/special_functions/expm1.hpp>
#include <boost/multiprecision/cpp_int.hpp>
#include "calc/internal/helpers.hpp"
#include "calc/pub/error_messages.hpp"
#include "calc/pub/errors.hpp"
#include "eval/internal/deadline.hpp"
#include "eval/internal/helpers.hpp"
#include "eval/internal/scalar.hpp"
#include "eval/pub/eval.hpp"
#include "eval/pub/literal.hpp"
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

CppRat faulhaber_sum(const std::vector<CppRat> &coeffs, const BigInt &a, const BigInt &b) {
    // Sum_{n=a}^{b} sum_k c_k n^k = sum_k c_k (S_k(b) - S_k(a-1)).
    const BigInt before = a - 1;
    CppRat total = 0;
    for (std::size_t k = 0; k < coeffs.size(); ++k) {
        const CppRat &c = coeffs.at(k);
        if (c == 0)
            continue;
        const int degree = static_cast<int>(k);
        total += c * (S_k(degree, b) - S_k(degree, before));
    }
    return total;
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

/// Read an optional the caller knows is engaged. Raises rather than reading an empty one, so a
/// broken invariant surfaces instead of quietly becoming a wrong number.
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
// periodic_trig_sum joins a phase with these, defined next to trig_sum.
Value angle_sum(
    bool is_sin,
    const Value &sin_a,
    const Value &cos_a,
    const Value &sin_b,
    const Value &cos_b,
    const Calculator &calc,
    Calculator::AngleUnit unit);
Value trig_at(
    bool is_sin,
    const CppRat &q,
    const Scalar &phi,
    const Calculator &calc,
    Calculator::AngleUnit unit);
void require_angle_digits(const Value &angle, const BigInt &times);

// Drop trailing (highest-degree) zero coefficients so the degree stays exact.
void trim(Poly &p) {
    while (p.size() > 1 && scalar_is_zero(p.back()))
        p.pop_back();
}
// r = a + sign*b, coefficient by coefficient (same index = same degree).
Poly poly_add(const Poly &a, const Poly &b, int sign) {
    Poly r(std::max(a.size(), b.size()), scalar_zero()); // room for the higher degree
    for (std::size_t idx = 0; idx < a.size(); ++idx)     // copy a in
        r[idx] = a[idx];
    for (std::size_t idx = 0; idx < b.size(); ++idx) { // add (sign +1) or subtract (sign -1) b
        Scalar &sum = r.at(idx);
        sum = scalar_add(sum, b.at(idx), sign);
    }
    trim(r);
    return r;
}
// r = a * b. Multiplying two polynomials distributes every term of a over every term of b;
// since x^ia * x^ib = x^(ia+ib), grouping the products by degree IS a convolution of the
// coefficient vectors, so a[ia]*b[ib] accumulates at r[ia+ib]. That is why powers use it too.
//
// See: https://en.wikipedia.org/wiki/Cauchy_product
Poly poly_mul(const Poly &a, const Poly &b) {
    Poly r(a.size() + b.size() - 1, scalar_zero());     // degree(a*b) = degree a + degree b
    for (std::size_t ia = 0; ia < a.size(); ++ia)       // every term of a
        for (std::size_t ib = 0; ib < b.size(); ++ib) { // times every term of b
            Scalar &sum = r.at(ia + ib);                // accumulate at degree ia+ib
            sum = scalar_add(sum, scalar_mul(a.at(ia), b.at(ib)), 1);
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
        return (a.size() == 1 && scalar_is_zero(a.front())) ? std::optional<Poly>(std::move(a))
                                                            : std::nullopt;
    Poly q(a.size() - db, scalar_zero());
    for (std::size_t k = q.size(); k-- > 0;) {
        q.at(k) = scalar_div(a.at(k + db), b.at(db)); // cancel the current leading term of a
        for (std::size_t j = 0; j <= db; ++j) {       // subtract q[k] * x^k * b
            Scalar &rest = a.at(k + j);
            rest = scalar_add(rest, scalar_mul(q.at(k), b.at(j)), -1);
        }
    }
    trim(a); // what remains below degree db is the remainder
    if (a.size() != 1 || !scalar_is_zero(a[0]))
        return std::nullopt; // nonzero remainder: not a polynomial
    return q;
}

// The single inner token span of a group, or nullopt if it has not one element.
std::optional<std::span<const Token>> paren_element(const parser::ParenToken &p) {
    if (p.elements.size() != 1)
        return std::nullopt;
    return parser::element_tokens(p.elements.front());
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
    Poly poly;           // low degree first (Poly), the argument (Trig), or {k} (Geo): r e^{k}
    Scalar c;            // the constant (Const), or the multiplier (Geo, Trig)
    Scalar r;            // the base (Geo)
    bool is_sin = false; // Trig: sin vs cos
    bool reads = false;  // whether its tokens read the loop's variable
};

ClosedTerm ct_const(const Scalar &c) {
    return {ClosedTerm::Kind::Const, {}, c, scalar_zero()};
}

// A Number, named constant, or non-loop Char as a var-free Const term: exactly rational when it
// can be, otherwise a symbol carrying the constant's or variable's identity.
std::optional<ClosedTerm> token_term(const Token &tok) {
    if (tok.kind == TokenKind::Const) {
        const auto id = std::get<parser::ConstToken>(tok.data).id;
        const Value v = const_value(id);
        if (const auto exact = const_coeff(v))
            return ct_const(scalar_rational(*exact)); // a constant that is exactly rational
        if (!std::holds_alternative<double>(v))
            return std::nullopt; // the imaginary unit is a Complex, not a symbol
        return ct_const(scalar_symbol(id));
    }
    const Value v = tok.kind == TokenKind::Number
                        ? literal_value(std::get<parser::NumberToken>(tok.data).value)
                        : resolve_name(std::string(1, std::get<parser::CharToken>(tok.data).value));
    if (const auto exact = const_coeff(v))
        return ct_const(scalar_rational(*exact));
    if (tok.kind == TokenKind::Char && std::holds_alternative<double>(v)) {
        // Zero is exactly rational, and it has to stay so: every zero test downstream (a divisor,
        // a cancelled coefficient) answers without resolving a symbol.
        if (std::get<double>(v) == 0.0)
            return ct_const(scalar_rational(CppRat(0)));
        return ct_const(scalar_variable(std::get<parser::CharToken>(tok.data).value));
    }
    return std::nullopt; // no exact value and no name: constant_part takes it
}

// A polynomial value, normalized: a degree-0 polynomial folds back to a Const.
ClosedTerm ct_from_poly(Poly p) {
    trim(p);
    if (p.size() == 1)
        return ct_const(p[0]);
    return {ClosedTerm::Kind::Poly, std::move(p), scalar_zero(), scalar_zero()};
}

// c*r^n, normalized: r == 1 is the constant c, r == 0 is degenerate, c == 0 is identically 0.
// The r == 0 decline stays ahead of the c == 0 fold: a product adds its exponents up, so
// prod_{n=-2}^{2} 0^{n} would be 0^0 = 1, where the loop raises the math error of 0^{-2}.
std::optional<ClosedTerm> ct_geo(const Scalar &c, const Scalar &r, Poly k = {}) {
    if (scalar_is_zero(r))
        return std::nullopt;
    if (scalar_is_zero(c))
        return ct_const(c);
    if (!k.empty() && scalar_is_zero(k.front()))
        k.clear();
    if (scalar_is_rational(r) && r.coeff == 1 && k.empty())
        return ct_const(c);
    return ClosedTerm{ClosedTerm::Kind::Geo, std::move(k), c, r};
}

// c*trig(<arg>), coefficient starts at 1 and is folded in by ct_mul/ct_negate.
ClosedTerm ct_trig(bool is_sin, Poly arg) {
    return {ClosedTerm::Kind::Trig, std::move(arg), scalar_one(), scalar_zero(), is_sin};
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
        scalar_equal(a.r, b.r) && std::ranges::equal(a.poly, b.poly, scalar_equal)) {
        return ct_geo(scalar_add(a.c, b.c, sign), a.r, a.poly);
    }
    const auto pa = ct_poly_view(a);
    const auto pb = ct_poly_view(b);
    if (!pa || !pb)
        return std::nullopt;
    return ct_from_poly(poly_add(*pa, *pb, sign));
}

// a * b. A polynomial times a geometric term (n^2 * 2^n) has no single closed form.
std::optional<ClosedTerm> ct_mul(const ClosedTerm &a, const ClosedTerm &b) {
    if (a.kind == ClosedTerm::Kind::Trig || b.kind == ClosedTerm::Kind::Trig) {
        const bool a_is_trig = a.kind == ClosedTerm::Kind::Trig;
        const ClosedTerm &other = a_is_trig ? b : a;
        if (other.kind == ClosedTerm::Kind::Const) {
            ClosedTerm t = a_is_trig ? a : b;
            t.c = scalar_mul(t.c, other.c);
            return t;
        }
        return std::nullopt; // trig*trig, trig*poly, trig*geo: no single closed term
    }
    if (a.kind == ClosedTerm::Kind::Geo || b.kind == ClosedTerm::Kind::Geo) {
        if (a.kind == ClosedTerm::Kind::Poly || b.kind == ClosedTerm::Kind::Poly)
            return std::nullopt;
        // (c_a r_a^n)(c_b r_b^n) = (c_a c_b)(r_a r_b)^n.
        return ct_geo(
            scalar_mul(a.c, b.c), scalar_mul(ct_base(a), ct_base(b)), poly_add(a.poly, b.poly, 1));
    }
    const auto pa = ct_poly_view(a);
    const auto pb = ct_poly_view(b);
    if (!pa || !pb)
        return std::nullopt; // unreachable here (neither is Geo), but keeps the access checked
    auto r = poly_mul(*pa, *pb);
    if (r.size() > kMaxDegree + 1)
        return std::nullopt;
    return ct_from_poly(std::move(r));
}

// a / b. The divisor must be var-free (a Const, scaling) or geometric (Geo/Geo, Const/Geo).
std::optional<ClosedTerm> ct_div(const ClosedTerm &a, const ClosedTerm &b) {
    if (a.kind == ClosedTerm::Kind::Trig || b.kind == ClosedTerm::Kind::Trig) {
        if (a.kind == ClosedTerm::Kind::Trig && b.kind == ClosedTerm::Kind::Const) {
            if (scalar_is_zero(b.c))
                calc_detail::math_error();
            ClosedTerm t = a;
            t.c = scalar_div(a.c, b.c);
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
        for (auto &co : r)
            co = scalar_div(co, b.c);
        return ct_from_poly(std::move(r));
    }
    if (a.kind == ClosedTerm::Kind::Poly)
        return std::nullopt; // polynomial / geometric
    return ct_geo(
        scalar_div(a.c, b.c), scalar_div(ct_base(a), ct_base(b)), poly_add(a.poly, b.poly, -1));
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
std::optional<CppRat> affine_pow(const CppRat &c, const CppRat &e, LatexKind kind) {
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
    if ((base_bits > 1 && BigInt(base_bits) * mag > BigInt(kMaxRatioBits)) ||
        mag > BigInt(std::numeric_limits<std::int64_t>::max()))
        throw CalculatorError(
            errmsg::iterated_range_too_large(iterated_op_name(kind)), ErrorKind::Invalid);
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

// The sum or product whose body is walked.
struct Loop {
    LatexKind kind;
    char var;
    const Calculator *calc;
    Calculator::AngleUnit unit;
    const BigInt *first;
    const BigInt *last;
    bool *divides_by_zero; // raised once the whole body is read, so an earlier error comes first
    bool in_angle = false;
};

int sign_at(const Poly &p, const BigInt &n) {
    const Scalar x = scalar_rational(CppRat(n));
    Scalar v = scalar_zero();
    for (std::size_t i = p.size(); i-- > 0;)
        v = scalar_add(scalar_mul(v, x), p.at(i), 1);
    if (scalar_is_rational(v))
        return v.coeff.sign();
    if (scalar_is_zero(v))
        return 0;
    return negative_real(scalar_eval(v)) ? -1 : 1;
}

// The n of [a, b] at which p takes another sign, a included. Where p(n+1) - p(n) keeps its sign p
// only rises or only falls, so halving finds the change.
std::vector<BigInt> sign_changes(const Poly &p, const BigInt &a, const BigInt &b) {
    std::vector<BigInt> out{a};
    if (p.size() == 1)
        return out;
    Poly step(p.size() - 1, scalar_zero());
    for (std::size_t k = 1; k < p.size(); ++k)
        for (std::size_t j = 0; j < k; ++j) {
            Scalar part = p.at(k);
            part.coeff *= calc_detail::binom(static_cast<long long>(k), static_cast<long long>(j));
            step.at(j) = scalar_add(step.at(j), part, 1);
        }
    std::vector<BigInt> turns = sign_changes(step, a, b);
    turns.push_back(b);
    for (std::size_t i = 1; i < turns.size(); ++i) {
        BigInt same = turns.at(i - 1);
        BigInt other = turns.at(i);
        const int sign = sign_at(p, same);
        if (sign_at(p, other) == sign)
            continue;
        while (other - same > 1) {
            check_deadline();
            const BigInt mid = (same + other) / 2;
            (sign_at(p, mid) == sign ? same : other) = mid;
        }
        out.push_back(other);
    }
    return out;
}

// The magnitude of a double or a BigReal.
double real_size(const Value &v) {
    const auto *b = std::get_if<BigReal>(&v);
    return std::abs(b != nullptr ? to_double(*b) : std::get<double>(v));
}

// A zero of a polynomial is smaller than 1 + its largest coefficient over the leading one. Twice
// that quotient leaves room for the rounding of a double. See:
// https://en.wikipedia.org/wiki/Geometrical_properties_of_polynomial_roots
constexpr double kZeroReach = 2.0;

// Whether a divisor is zero at an n of the range, which its quotient would hide. Only the part of
// the range that can hold a zero is searched.
bool hides_zero(const Poly &b, const Loop &loop) {
    double reach = 0;
    for (const Scalar &c : b)
        reach = std::max(
            reach,
            real_size(real_op(OpId::Mul, scalar_eval(scalar_div(c, b.back())), Value{kZeroReach})));
    BigInt first = *loop.first;
    BigInt last = *loop.last;
    if (std::isfinite(reach)) {
        const BigInt edge(std::ceil(reach));
        first = std::max(first, BigInt(-edge));
        last = std::min(last, edge);
    }
    for (const BigInt &n : sign_changes(b, first, last))
        if (sign_at(b, n) == 0)
            return true;
    return false;
}

bool is_loop_var(const Token &tok, const Loop *loop) {
    return loop != nullptr && std::get<parser::CharToken>(tok.data).value == loop->var;
}

// A value the evaluator gave, exact where it is exact; a complex number or a collection has none.
std::optional<Scalar> scalar_of_value(const Value &v) {
    if (const auto exact = const_coeff(v))
        return scalar_rational(*exact);
    if (!std::holds_alternative<double>(v) && !std::holds_alternative<BigReal>(v))
        return std::nullopt;
    Scalar s;
    s.real = v;
    return s;
}

// A part with no rule in the walk (a root, a remainder) is a constant when it does not read the
// variable, and the evaluator gives its value.
std::optional<ClosedTerm> constant_part(std::span<const Token> rpn, const Loop *loop) {
    if (loop == nullptr)
        return std::nullopt;
    // An op over constants has no token of its own to be remembered by.
    const bool one = rpn.size() == (takes_next_term(rpn.front()) ? 2U : 1U);
    const auto s = scalar_of_value(
        one ? eval_constant(rpn, *loop->calc, loop->unit) : eval_rpn(rpn, *loop->calc, loop->unit));
    return s ? std::optional(ct_const(*s)) : std::nullopt;
}

// A term to a constant whole power: by repeated multiplication up to kMaxDegree, which convolves a
// polynomial with itself and folds a geometric base too, (c r^n)^k = c^k (r^k)^n (G2).
std::optional<ClosedTerm> whole_power(const ClosedTerm &base, const CppRat &exponent) {
    if (boost::multiprecision::denominator(exponent) != 1)
        return std::nullopt;
    const BigInt num = boost::multiprecision::numerator(exponent);
    const bool neg = num < 0;
    // A negative exponent closes for a Const base (reciprocal) or a Geo base (G2: 1/(c r^n) =
    // (1/c)(1/r)^n, still geometric); a Poly base to a negative power (n^{-2}) is not a polynomial.
    if (neg && base.kind != ClosedTerm::Kind::Const && base.kind != ClosedTerm::Kind::Geo)
        return std::nullopt;
    const BigInt mag = neg ? -num : num;
    ClosedTerm acc = ct_const(scalar_one());
    if (mag > static_cast<std::int64_t>(kMaxDegree)) {
        // A whole constant has no degree, only the integers' own bound (2^{64}), which reads no
        // base under 2.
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
    return neg ? ct_div(ct_const(scalar_one()), acc) : acc;
}

// constant ^ (a n + b) = c^b * (c^a)^n: geometric, with ratio c^a and coefficient c^b (G1). The
// bare variable is the a=1, b=0 case.
std::optional<ClosedTerm>
exponential_term(const Scalar &base, const Poly &exponent, LatexKind kind) {
    const Scalar &b = exponent.front();
    const Scalar &a = exponent.back();
    // affine_pow needs an exact base and exponent; a symbol on either side takes the numeric path
    // instead. A power of e alone keeps its exponent there, the rest go on by the value.
    if (scalar_is_rational(base) && scalar_is_rational(b) && scalar_is_rational(a)) {
        const auto ratio = affine_pow(base.coeff, a.coeff, kind);
        const auto coeff = affine_pow(base.coeff, b.coeff, kind);
        if (!ratio || !coeff)
            return std::nullopt;
        return ct_geo(scalar_rational(*coeff), scalar_rational(*ratio));
    }
    if (scalar_is_zero(base))
        return std::nullopt; // 0^{-3} is an error alone, and no term need reach it
    if (base.n_syms == 1 && base.coeff == 1 && !base.real &&
        base.syms.front().id == const_sym(consts::ConstId::EulerNumber)) {
        const Scalar k = scalar_rational(CppRat(base.syms.front().exp));
        const auto front = scalar_of_value(apply(
            Calculator{}, OpId::Exp, {scalar_eval(scalar_mul(k, b))}, Calculator::AngleUnit::RAD));
        return ct_geo(
            unwrap(front, "exponential_term: exp of a real"), scalar_one(), {scalar_mul(k, a)});
    }
    const Value value = scalar_eval(base);
    const auto ratio = scalar_of_value(real_op(OpId::Pow, value, scalar_eval(a)));
    const auto coeff = scalar_of_value(real_op(OpId::Pow, value, scalar_eval(b)));
    if (!ratio || !coeff)
        return std::nullopt;
    return ct_geo(*coeff, *ratio);
}

// base ^ exp. Two terms in the variable have no closed form (n^n), nor does a constant to a degree
// past the first (2^{n^2}).
std::optional<ClosedTerm> ct_pow(const ClosedTerm &base, const ClosedTerm &exp, const Loop *loop) {
    if (exp.kind == ClosedTerm::Kind::Const) {
        // whole_power reads a rational only, so a symbol would be dropped: n^{pi} read as n^1.
        if (!scalar_is_rational(exp.c))
            return std::nullopt;
        return whole_power(base, exp.c.coeff);
    }
    if (base.kind == ClosedTerm::Kind::Const && exp.kind == ClosedTerm::Kind::Poly &&
        exp.poly.size() == 2)
        return exponential_term(base.c, exp.poly, loop->kind);
    return std::nullopt;
}

// Walk the body RPN, classifying it as a single Const / Poly / Geo term, or nullopt when it is
// none of those (a call of n, a variable divisor, a polynomial times a geometric term, etc.).
// Examples: n^2 - 3n -> Poly[0,-3,1]; 2^n -> Geo(1,2); 5 -> Const(5); mod(n,5) -> nullopt.
// `loop->kind` is only carried for the one error this walk can raise (affine_pow's ratio-size
// cap): the same walk serves \sum and \prod, so the message has to name the caller's operator.
// `reads` is set when the row reads the loop's variable. A row under an op with no rule is walked
// for that alone (`look`), so nothing in it is evaluated twice.
std::optional<ClosedTerm>
classify_walk(std::span<const Token> rpn, const Loop *loop, bool &reads, bool look) {
    std::vector<ClosedTerm> stack;
    std::vector<std::size_t> begins; // where each operand's tokens start in the row
    for (std::size_t i = 0; i < rpn.size(); ++i) {
        const Token &tok = rpn.subspan(i).front();
        std::size_t begin = i;
        std::optional<ClosedTerm> t; // left empty by a part with no rule below
        bool part_reads = false;
        std::vector<Token> scratch;
        const auto walk = [&](std::span<const Token> row, bool only_look) {
            return only_look ? classify_walk(row, loop, part_reads, true)
                             : classify_walk(rpn_of(row, scratch), loop, part_reads, false);
        };
        const auto divide = [&](const ClosedTerm &a, const ClosedTerm &b) {
            auto q = ct_div(a, b);
            if (q && b.kind == ClosedTerm::Kind::Poly && (loop->in_angle || a.c.real) &&
                hides_zero(b.poly, *loop))
                *loop->divides_by_zero = true;
            return q;
        };
        const auto look_into = [&](const std::vector<parser::ParenElement> &elements) {
            for (const auto &element : elements)
                walk(parser::element_tokens(element), true);
        };
        switch (tok.kind) {
        // A numeric literal, named constant, or non-loop letter is a var-free constant: an exact
        // Rational when it is one, otherwise a symbol (pi, a double-bound variable).
        case TokenKind::Number:
        case TokenKind::Const:
            if (!look)
                t = token_term(tok);
            break;
        // The bound variable is the polynomial n = [0,1]; any other letter is a loop constant.
        case TokenKind::Char:
            part_reads = is_loop_var(tok, loop);
            if (!look)
                t = part_reads ? ct_from_poly({scalar_zero(), scalar_one()}) : token_term(tok);
            break;
        // A group: recurse into its single element and push the sub-body's term.
        case TokenKind::Paren:
            if (!std::get<parser::ParenToken>(tok.data).has_open)
                continue; // the evaluator skips a stray close too
            if (const auto inner = paren_element(std::get<parser::ParenToken>(tok.data)))
                // The evaluator reads a token alone in a bracket where it stands.
                t = inner->size() == 1 ? classify_walk(*inner, loop, part_reads, look)
                                       : walk(*inner, look);
            else
                look_into(std::get<parser::ParenToken>(tok.data).elements);
            break;
        case TokenKind::Latex: {
            const auto &lx = std::get<parser::LatexToken>(tok.data);
            const bool has_rule = lx.kind == LatexKind::Pow || lx.kind == LatexKind::Frac;
            const auto left = walk(lx.left, look || !has_rule);
            const auto right = walk(lx.right, !left);
            if (left && right)
                t = lx.kind == LatexKind::Pow ? ct_pow(*left, *right, loop) : divide(*left, *right);
            break;
        }
        // Operators pop their operand terms and combine them.
        case TokenKind::Op: {
            if (look)
                break;
            const OpId id = std::get<parser::OpToken>(tok.data).op_id;
            const bool binary = ops::op_spec(id)->arity == ops::Arity::Binary;
            if (stack.size() < (binary ? ops::kBinaryOperands : 1U))
                return std::nullopt;
            ClosedTerm b = std::move(stack.back());
            part_reads = b.reads;
            stack.pop_back();
            begin = begins.back();
            begins.pop_back();
            if (id == OpId::Negate) {
                t = ct_negate(std::move(b));
            } else if (id == OpId::Fact) {
                const auto whole = whole_const(b);
                const auto n = whole ? tcalc::int64_of(*whole) : std::nullopt;
                if (const auto f = n ? calc_detail::factorial_within(*n) : std::nullopt)
                    t = ct_const(scalar_rational(CppRat(*f)));
            } else if (binary) {
                const ClosedTerm a = std::move(stack.back());
                part_reads = part_reads || a.reads;
                stack.pop_back();
                begin = begins.back();
                begins.pop_back();
                if (id == OpId::Add)
                    t = ct_add(a, b, 1);
                else if (id == OpId::Sub)
                    t = ct_add(a, b, -1);
                else if (id == OpId::Mul)
                    t = ct_mul(a, b);
                else if (id == OpId::Div)
                    t = divide(a, b);
            }
            break;
        }
        case TokenKind::Call: {
            const auto &call = std::get<parser::CallToken>(tok.data);
            const bool is_sin = call.op_id == OpId::Sin;
            look_into(call.args);
            // A constant sine is a number, not a wave: sin(2) n is a polynomial.
            if (look || !part_reads || (!is_sin && call.op_id != OpId::Cos) ||
                call.args.size() != 1)
                break;
            Loop angle = *loop;
            angle.in_angle = true;
            const auto arg = classify_walk(
                rpn_of(parser::element_tokens(call.args.front()), scratch),
                &angle,
                part_reads,
                false);
            if (auto poly = arg ? ct_poly_view(*arg) : std::nullopt)
                t = ct_trig(is_sin, std::move(*poly));
            break;
        }
        default:
            return std::nullopt;
        }
        if (look) {
            reads = reads || part_reads;
            if (reads)
                return std::nullopt;
            continue;
        }
        const std::size_t end = i + (takes_next_term(tok) ? 2 : 1);
        if (!t && end <= rpn.size()) {
            walk(rpn.subspan(i + 1, end - i - 1), true);
            if (!part_reads)
                t = constant_part(rpn.subspan(begin, end - begin), loop);
            i = end - 1;
        }
        reads = reads || part_reads;
        if (!t) {
            if (!reads)
                classify_walk(rpn.subspan(i + 1), loop, reads, true);
            return std::nullopt;
        }
        t->reads = part_reads;
        stack.push_back(std::move(*t));
        begins.push_back(begin);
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

// The exact core computed the coefficient's rational part; its symbols factor out of the sum, so
// they resolve once here. Through apply, not a bare multiply: `exact` may be Rational, double or
// BigReal, and only apply lands the product in the arm brute would have reached.
Value with_symbols(
    const Value &exact, const Scalar &c, const Calculator &calc, Calculator::AngleUnit unit) {
    if (scalar_is_rational(c))
        return exact;
    return apply(calc, OpId::Mul, {exact, scalar_eval(scalar_symbols_of(c))}, unit);
}

// 1 + q + ... + q^{count-1} for q = e^{x} or -e^{x} with x <= 0. expm1 keeps the digits of 1 - q
// where q is near 1.
template <class T> T geometric_factor(const T &x, const T &count, bool negative, bool odd) {
    using boost::math::expm1;
    using std::exp;
    if (x == 0)
        return negative ? T(odd ? 1 : 0) : count;
    const T last = count * x;
    const T top = negative && odd ? T(1 + exp(last)) : T(-expm1(last));
    return top / (negative ? T(1 + exp(x)) : T(-expm1(x)));
}

// sum_{n=a}^{b} c r^n e^{kn}, where the ratio r e^{k} is no exact number. The largest term goes out
// front, so no two huge powers are subtracted. The logarithm says which one it is: the ratio can
// round to 1.
Value real_geometric_sum(
    const Value &c,
    const Value &r,
    const Value &k,
    const BigInt &a,
    const BigInt &b,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const auto unary = [&](OpId id, const Value &x) { return apply(calc, id, args_of(x), unit); };
    const bool has_r = r != Value{Rational(1)};
    const bool has_k = k != Value{Rational(0)};
    const auto power = [&](const BigInt &n) {
        const Value m = tcalc::to_value(n);
        Value p = has_r ? real_op(OpId::Pow, r, m) : r;
        if (!has_k)
            return p;
        const Value e = unary(OpId::Exp, real_op(OpId::Mul, k, m));
        return has_r ? real_op(OpId::Mul, p, e) : e;
    };
    const bool negative = negative_real(r);
    const Value size = negative ? unary(OpId::Negate, r) : r;
    const auto log_of = [&](const Value &x, const Value &y) {
        if (!has_k)
            return unary(OpId::Ln, x);
        return has_r ? real_op(OpId::Add, y, unary(OpId::Ln, x)) : y;
    };
    const auto big_log = [&] {
        const Value one{BigReal(1)};
        return log_of(real_op(OpId::Mul, size, one), real_op(OpId::Mul, k, one));
    };
    // A double would lose digits of a BigReal k, and each term takes e^{kn} with all of them.
    const Value log = std::holds_alternative<BigReal>(k)
                          ? big_log()
                          : log_of(size, real_op(OpId::Mul, k, Value{1.0}));
    const bool grows = !negative_real(log);
    const BigInt count = b - a + 1;
    const bool odd = calc_detail::odd_integer(count);
    const Value front = real_op(OpId::Mul, c, power(grows ? b : a));
    const auto *l = std::get_if<double>(&log);
    // A BigReal front has digits for a BigReal factor, unless the ratio itself is a double.
    if (l != nullptr &&
        (std::holds_alternative<double>(front) || std::holds_alternative<double>(r)))
        return real_op(
            OpId::Mul,
            front,
            Value{geometric_factor(-std::abs(*l), count.convert_to<double>(), negative, odd)});
    const auto x = std::get<BigReal>(l == nullptr ? log : big_log());
    return real_op(
        OpId::Mul,
        front,
        Value{geometric_factor(BigReal(-abs(x)), tcalc::to_big(count), negative, odd)});
}

// sum_{n=a}^{b} c*r^n = c (r r^b - r^a) / (r - 1), for r != 1. Through apply, so the powers read a
// whole exponent and each step lands in the arm term by term would: an integer stays one within its
// bound, and past either end of double's range it is a BigReal.
Value geometric_sum(const Value &c, const Value &r, const BigInt &a, const BigInt &b) {
    const Value first = real_op(OpId::Pow, r, tcalc::to_value(a));
    const Value last = real_op(OpId::Pow, r, tcalc::to_value(b));
    if (const auto *big = std::get_if<BigReal>(&last); big != nullptr && isinf(*big))
        return real_op(
            OpId::Mul, c, last); // first can be infinite too, and their difference is nan
    const Value span = real_op(OpId::Sub, real_op(OpId::Mul, r, last), first);
    const Value sum =
        real_op(OpId::Div, real_op(OpId::Mul, c, span), real_op(OpId::Sub, r, Value{Rational(1)}));
    return real_op(OpId::Add, Value{Rational(0)}, sum); // the loop's own start, so its arm
}

bool whole_turns(const CppRat &half_turns) {
    return boost::multiprecision::denominator(CppRat(half_turns / 2)) == 1;
}

// The argument in half turns: turns[i] is the coefficient of n^i for i >= 1, all exact. The
// constant term is separate because it does not have to be exact for the summand to repeat: it
// only shifts the phase. When it is exact too the whole sum can be; when it is not it stays 0 here
// and periodic_trig_sum joins it to the finished sums.
struct PeriodicArg {
    std::vector<CppRat> turns; // index 0 is the coefficient of n^1
    CppRat phase_turns = 0;
    std::int64_t period = 0; // 2Q, Q the common denominator of turns
};

// A period past this many terms would cost more than the brute loop it replaces, and anything a
// user writes is far below it. Also keeps 2Q and its square inside int64 by a wide margin.
constexpr std::int64_t kMaxPeriod = 4096;

std::optional<PeriodicArg>
periodic_arg(const Poly &coeffs, const Calculator &calc, Calculator::AngleUnit unit) {
    // A constant argument is trig_sum's zero slope.
    if (coeffs.size() == 1)
        return std::nullopt;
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
    if (q > kMaxPeriod / 2)
        return std::nullopt; // the per-step cap above is looser than this; a q just under it
                             // (e.g. 2049) still fails here
    out.period = 2 * q;
    return out;
}

// T(n) modulo two turns for n = start .. start+count-1, in steps of 1/half of a half turn. Each is
// a polynomial over whole numbers modulo 2*half, so no fraction is reduced on the way.
std::vector<std::int64_t> periodic_steps(
    const PeriodicArg &arg, std::int64_t half, const BigInt &start, std::uint64_t count) {
    const std::int64_t m = 2 * half;
    const auto modulo = [m](const BigInt &x) {
        const BigInt r = x % m;
        return static_cast<std::int64_t>(r < 0 ? BigInt(r + m) : r);
    };
    const auto steps_of = [&](const CppRat &t) {
        return modulo(boost::multiprecision::numerator(CppRat(t * half)));
    };
    std::vector<std::int64_t> coeffs{steps_of(arg.phase_turns)};
    for (const CppRat &t : arg.turns)
        coeffs.push_back(steps_of(t));
    std::vector<std::int64_t> out;
    __int128 n = modulo(start);
    for (std::uint64_t i = 0; i < count; ++i, n = (n + 1) % m) {
        __int128 at = 0;
        for (std::size_t k = coeffs.size(); k-- > 0;)
            at = (at * n + coeffs.at(k)) % m;
        out.push_back(static_cast<std::int64_t>(at));
    }
    return out;
}

// num/den in [0, 2) as a sign and a key num in [0, den/2], where sine and cosine are both
// non-negative, so a key names one magnitude and two terms are exact opposites exactly when they
// share a key and differ in sign. Every intermediate stays inside the denominator the reduction
// already fitted into int64, so none of this can overflow.
std::pair<std::int64_t, int> canonical_half_turn(bool is_sin, std::int64_t num, std::int64_t den) {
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
    return {num, sign};
}

// Sum the terms, given in steps of 1/half of a half turn. Shared by periodic_trig_sum's period and
// its tail.
//
// Exact terms add exactly. The rest are collected by canonical key rather than folded on sight,
// so a pair like sin(60 deg) and sin(240 deg) cancels as a pair of integers. Folding first would
// leave the rounding residue of two doubles instead, which is what made a period whose irrational
// parts sum to zero come out at 1e-16.
Value sum_periodic_terms(
    const std::vector<std::int64_t> &terms,
    std::int64_t half,
    bool is_sin,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const auto fn = is_sin ? Calculator::TrigFn::Sin : Calculator::TrigFn::Cos;
    Value total{Rational(0)};
    std::map<std::int64_t, std::int64_t> residual;
    for (const std::int64_t step : terms) {
        const Rational t(step, half);
        if (const auto exact = calc.exact_half_turns(fn, t)) {
            total = apply(calc, OpId::Add, {total, Value{*exact}}, unit);
            continue;
        }
        const auto [key, sign] = canonical_half_turn(is_sin, step, half);
        residual[key] += sign;
    }
    // Only what survived cancellation is folded, once per key and scaled by its multiplicity.
    for (const auto &[key, n] : residual) {
        if (n == 0)
            continue;
        const double v = calc.real_half_turns(fn, Rational(key, half)) * static_cast<double>(n);
        total = apply(calc, OpId::Add, {total, Value{v}}, unit);
    }
    return total;
}

// The rounding of a period of up to kMaxPeriod terms stays far below it.
constexpr double kVanishingSum = 1e-6;

// Whether a period's terms sum to exactly 0. With m = 2*half each term is a power of the m-th root
// of unity z (sin and cos as z^j -+ z^{-j}). For a prime p of m the p powers m/p apart sum to 0,
// and that is the only relation, so writing the last of each such p through the others leaves
// independent powers: the sum is 0 if no count is left.
//
// See: https://en.wikipedia.org/wiki/Root_of_unity#Summation
bool vanishes(const std::vector<std::int64_t> &terms, std::int64_t half, bool is_sin) {
    // Unsigned: m fits int64, and a step past it does not.
    const std::uint64_t m = 2 * static_cast<std::uint64_t>(half);
    std::map<std::uint64_t, std::int64_t> counts;
    for (const std::int64_t step : terms) {
        const auto j = static_cast<std::uint64_t>(step);
        counts[j] += 1;
        counts[(m - j) % m] += is_sin ? -1 : 1;
    }
    // A prime past the number of terms has no full set among them.
    std::uint64_t rest = m;
    for (std::uint64_t p = 2; p <= 2 * terms.size() + 1; ++p) {
        if (rest % p != 0)
            continue;
        std::uint64_t power = 1;
        for (; rest % p == 0; rest /= p)
            power *= p;
        for (const auto [j, n] : std::map(counts)) {
            if ((j % power) / (power / p) != p - 1)
                continue;
            for (std::uint64_t k = 0; k < p; ++k)
                counts[(j + k * (m / p)) % m] -= n;
        }
    }
    std::erase_if(counts, [](const auto &c) { return c.second == 0; });
    return counts.empty();
}

// count = whole periods * one period + a tail. Every term of a whole period is the same set of
// values, so the period is summed once.
std::optional<Value> periodic_trig_sum(
    const ClosedTerm &t,
    const BigInt &a,
    const BigInt &b,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    auto arg = periodic_arg(t.poly, calc, unit);
    if (!arg)
        return std::nullopt;
    const auto period = static_cast<std::uint64_t>(arg->period);
    const auto [whole, rem] = calc_detail::trunc_div(BigInt(b - a + 1), BigInt(period));
    // Below the period, which kMaxPeriod keeps small.
    const auto tail = rem.convert_to<std::uint64_t>();
    // A linear argument's terms are evenly spaced around the circle, so a period of them sums to
    // 0 unless each step is whole turns; summed in double, sevenths left 1e-16 per period.
    // See: https://en.wikipedia.org/wiki/Root_of_unity#Summation
    const bool cancels = arg->turns.size() == 1 && !whole_turns(arg->turns.front());
    const Scalar &phi = t.poly.front();
    const auto phase = scalar_half_turns(phi, calc, unit);
    const bool exact_phase =
        phase && tcalc::int64_of(BigInt(boost::multiprecision::denominator(*phase) * arg->period));
    if (exact_phase)
        arg->phase_turns = *phase;
    const std::int64_t half = std::lcm(
        arg->period / 2,
        boost::multiprecision::denominator(arg->phase_turns).convert_to<std::int64_t>());
    // T(n+period) - T(n) is a whole number of turns (see periodic_arg above), so any `period`
    // consecutive terms sum to the same value: start at 0, not a, so the indices stay small.
    // Skipped when whole == 0: the multiply would discard it anyway.
    const auto one_period =
        periodic_steps(*arg, half, BigInt(0), whole != 0 && !cancels ? period : 0);
    const auto rest = periodic_steps(*arg, half, a, tail);
    const auto sum = [&](bool is_sin) {
        Value total = sum_periodic_terms(one_period, half, is_sin, calc, unit);
        // An exact sum is right as it is, and a rounded 0 comes out far under the bound.
        if (!std::holds_alternative<Rational>(total) && real_size(total) < kVanishingSum &&
            vanishes(one_period, half, is_sin))
            total = Value{Rational(0)};
        total = apply(calc, OpId::Mul, {total, tcalc::to_value(whole)}, unit);
        return apply(
            calc, OpId::Add, {total, sum_periodic_terms(rest, half, is_sin, calc, unit)}, unit);
    };
    Value total;
    if (exact_phase) {
        total = sum(t.is_sin);
    } else {
        // Added to each term, an inexact phase would leave no two of them exact opposites.
        total = angle_sum(
            t.is_sin,
            sum(true),
            sum(false),
            trig_at(true, CppRat(0), phi, calc, unit),
            trig_at(false, CppRat(0), phi, calc, unit),
            calc,
            unit);
    }
    // with_symbols only factors in the symbolic part; per its own contract (see above), the
    // caller must already have multiplied in the coefficient's rational part, same as the
    // geometric branch does by passing term->c.coeff into geometric_sum.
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
    const Value p = scalar_eval(phi);
    require_angle_digits(p, 1);
    return angle_sum(
        is_sin,
        exact_angle_trig(true, q, calc, unit),
        exact_angle_trig(false, q, calc, unit),
        apply(calc, OpId::Sin, {p}, unit),
        apply(calc, OpId::Cos, {p}, unit),
        calc,
        unit);
}

// Past 2^53 a double has no digit after the point, so it does not say where on the circle it is.
void require_angle_digits(const Value &angle, const BigInt &times) {
    if (std::holds_alternative<double>(angle) &&
        real_size(real_op(OpId::Mul, angle, tcalc::to_value(times))) >=
            static_cast<double>(kExactIntLimit))
        throw CalculatorError(std::string(errmsg::kNeedsMultiprecision));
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
    if (turns && whole_turns(*turns)) {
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
// form above. Any other resolves to a double (sqrt(2)*n): k and phi go through the calc's own
// sin/cos so the angle unit matches brute.
// See: https://en.wikipedia.org/wiki/List_of_trigonometric_identities#Sums
std::optional<Value> trig_sum(
    const ClosedTerm &t,
    const BigInt &a,
    const BigInt &b,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    const Poly &arg = t.poly;
    if (arg.size() == 1)
        return exact_slope_trig_sum(t, CppRat(0), arg.front(), a, b, calc, unit);
    if (arg.size() > 2)
        return std::nullopt; // sin(n^2) has no closed form
    if (scalar_is_rational(arg.back()))
        return exact_slope_trig_sum(t, arg.back().coeff, arg.front(), a, b, calc, unit);
    const auto op = [&](OpId id, const Value &x, const Value &y) {
        return apply(calc, id, {x, y}, unit);
    };
    const auto sine = [&](const Value &x) { return apply(calc, OpId::Sin, {x}, unit); };
    const Value two{Rational(2)};
    const Value c = scalar_eval(t.c);
    const Value k = scalar_eval(arg.back());
    require_angle_digits(k, std::max(BigInt(abs(a)), BigInt(abs(b))));
    const Scalar &phi = arg.front();
    const Value count = tcalc::to_value(BigInt(b - a + 1));
    const Value half = sine(op(OpId::Div, k, two)); // sin(k/2)
    // Measured against k while k is small: its sine is small there without a full turn.
    if (real_size(half) < kTrigDegenerateEps * std::min(1.0, real_size(k))) {
        // k is (near) a full turn: the body is the constant trig(phi).
        return op(
            OpId::Mul, op(OpId::Mul, count, c), trig_at(t.is_sin, CppRat(0), phi, calc, unit));
    }
    const Value factor = op(OpId::Div, sine(op(OpId::Div, op(OpId::Mul, k, count), two)), half);
    const Value mid = op(OpId::Div, op(OpId::Mul, k, tcalc::to_value(BigInt(a + b))), two);
    const Value outer = angle_sum(
        t.is_sin,
        sine(mid),
        apply(calc, OpId::Cos, {mid}, unit),
        trig_at(true, CppRat(0), phi, calc, unit),
        trig_at(false, CppRat(0), phi, calc, unit),
        calc,
        unit);
    return op(OpId::Mul, op(OpId::Mul, c, factor), outer);
}

} // namespace

std::optional<Scalar> scalar_of_tokens(std::span<const Token> rpn) {
    // Without a loop nothing becomes a Poly, so the exponent branch that reads loop->kind is
    // unreachable.
    bool reads = false;
    const auto term = classify_walk(rpn, nullptr, reads, false);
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
        if (s.n_syms != 1 || s.real || s.syms.front().exp != 1 ||
            s.syms.front().id != const_sym(consts::ConstId::Pi))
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
    char var,
    const BigInt &first,
    const BigInt &last,
    const Calculator &calc,
    Calculator::AngleUnit unit) {
    bool divides_by_zero = false;
    const Loop loop{kind, var, &calc, unit, &first, &last, &divides_by_zero};
    bool reads = false;
    const auto term = classify_walk(rpn, &loop, reads, false);
    if (term && divides_by_zero)
        calc_detail::math_error();
    if (kind == LatexKind::Sum) {
        // A single closed term: Faulhaber for a polynomial (constant included), the geometric
        // formula for c*r^n. Anything else declines, and the caller brute-forces.
        if (!term)
            return std::nullopt;
        if (term->kind == ClosedTerm::Kind::Geo) {
            // A symbol in the ratio cannot factor out of the sum, so the whole term goes numeric.
            if (!scalar_is_rational(term->r) || !term->poly.empty()) {
                const Value ratio = scalar_eval(term->r);
                if (term->poly.empty() && (ratio == Value{1.0} || ratio == Value{BigReal(1)}))
                    return std::nullopt;
                return real_geometric_sum(
                    scalar_eval(term->c),
                    ratio,
                    scalar_eval(term->poly.empty() ? scalar_zero() : term->poly.front()),
                    first,
                    last,
                    calc,
                    unit);
            }
            // The ratio drives the exact formula; the coefficient's symbols factor out of the
            // sum, so they are resolved once and applied to the finished value.
            const Value exact = geometric_sum(
                value_from_big_rational(term->c.coeff),
                value_from_big_rational(term->r.coeff),
                first,
                last);
            return with_symbols(exact, term->c, calc, unit);
        }
        if (term->kind == ClosedTerm::Kind::Trig) {
            if (auto periodic = periodic_trig_sum(*term, first, last, calc, unit))
                return periodic;
            return trig_sum(*term, first, last, calc, unit);
        }
        const std::vector<Scalar> coeffs =
            term->kind == ClosedTerm::Kind::Const ? std::vector<Scalar>{term->c} : term->poly;
        // Like symbols add exactly, so they cancel before any double; unlike ones add as values,
        // since one double would overflow where a rational part passes its range
        // (\sum_{n=1}^{10^{400}} (π*n+1)).
        std::vector<Scalar> parts;
        for (std::size_t i = 0; i < coeffs.size(); ++i) {
            Scalar part = coeffs.at(i);
            std::vector<CppRat> one(i + 1);
            one.back() = part.coeff;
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
            total = apply(calc, OpId::Add, {total, value(parts.at(i))}, unit);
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
        // E is what the polynomial sum already computes. It is quadratic in the
        // range, so it overflows int64 long before first/last do; faulhaber_sum computes it in
        // exact CppRat, so nothing overflows on the way there -- the check belongs at conversion.
        const CppRat exp_sum = faulhaber_sum({CppRat(0), CppRat(1)}, first, last);
        const BigInt exp_num = boost::multiprecision::numerator(exp_sum); // denominator is 1
        const auto e = tcalc::int64_of(exp_num);
        if (!e)
            throw CalculatorError(errmsg::iterated_range_too_large("Product"), ErrorKind::Invalid);
        // Within the integers' bound the product is computed as one fraction, since it can cancel
        // into a whole number ((1/2) 2^n) that the two powers below would round.
        if (BigInt(*count) * rat_bitlen(term->c.coeff) +
                boost::multiprecision::abs(exp_num) * rat_bitlen(term->r.coeff) <=
            kMaxIntBits)
            return value_from_big_rational(
                rat_pow(term->c.coeff, *count) * rat_pow(term->r.coeff, *e));
        // Past it, the calculator's own ops, the ones the brute loop uses, pick the arm.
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
