/*
 * TCalc - High-performance native scientific calculator
 * Copyright (C) 2026 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "calc/pub/calculator.hpp"
#include "parser/pub/parser.hpp"
#include "value.hpp"

namespace tcalc::eval {

/// Gather operands into an argument vector by moving. A braced-init std::vector copies,
/// because an initializer_list hands out const references its elements cannot move from,
/// which for a Collection operand means copying every item.
template <class... Vs> std::vector<Value> args_of(Vs &&...vs) {
    std::vector<Value> out;
    out.reserve(sizeof...(vs));
    (out.push_back(std::forward<Vs>(vs)), ...);
    return out;
}

/// One element of a paren group or one call argument: a single token stands on its own,
/// a token run is a row.
Value eval_element(
    std::span<const parser::Token> element, const Calculator &c, Calculator::AngleUnit unit);

/// A name resolves against the store; an unset one is an error, never a zero.
Value resolve_name(const std::string &name);

/// Display name for an iterated op's error messages.
constexpr std::string_view iterated_op_name(parser::LatexKind kind) {
    return kind == parser::LatexKind::Sum ? "Sum" : "Product";
}

/// Whether v is a real operand below zero; a complex or a collection is neither.
bool negative_real(const Value &v);

/// Whether a token reads the next one: a sum or product its body, a logarithm with a base its
/// value.
bool takes_next_term(const parser::Token &t);

/// Puts the prior value of a slot back on exit, a throw included.
template <class T> class SlotScope {
  public:
    SlotScope(T &slot, T value)
        : slot_(slot)
        , prior_(std::exchange(slot, value)) {}
    ~SlotScope() { slot_ = prior_; }
    SlotScope(const SlotScope &) = delete;
    SlotScope &operator=(const SlotScope &) = delete;
    SlotScope(SlotScope &&) = delete;
    SlotScope &operator=(SlotScope &&) = delete;

  private:
    T &slot_;
    T prior_;
};

/// How a real that no exact arm holds is computed. A closed form is Wide, in BigReal at each step,
/// and its result is rounded. A loop is long, so all of it stays in double, a closed form in it
/// too.
enum class Reals : std::uint8_t { Unset, InLoop, Wide };
Reals &reals();

/// The double nearest to a BigReal, where one holds it; any other value as it is.
Value nearest_double(const Value &v);

/// An operand that does not read the variable of the loop it is in: evaluated here, and not again
/// while that loop runs.
Value eval_constant(
    std::span<const parser::Token> operand, const Calculator &c, Calculator::AngleUnit unit);

/// The same for an operand the loop meets later: evaluated there, the first time.
void keep_constant(std::span<const parser::Token> operand);

/// Forgets the constants a closed form took in BigReal, for the loop to evaluate as its own.
void constants_for_loop();

/// Lets a brute loop shunt each row once instead of on every step.
std::span<const parser::Token>
rpn_of(std::span<const parser::Token> tokens, std::vector<parser::Token> &scratch);

} // namespace tcalc::eval
