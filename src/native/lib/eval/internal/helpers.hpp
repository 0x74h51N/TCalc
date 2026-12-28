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

/// An operand that does not read the variable of the loop it is in: evaluated here, and not again
/// while that loop runs.
Value eval_constant(
    std::span<const parser::Token> operand, const Calculator &c, Calculator::AngleUnit unit);

/// Lets a brute loop shunt each row once instead of on every step.
std::span<const parser::Token>
rpn_of(std::span<const parser::Token> tokens, std::vector<parser::Token> &scratch);

} // namespace tcalc::eval
