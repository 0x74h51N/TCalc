/*
 * TCalc - High-performance native scientific calculator
 * Copyright (C) 2026 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include <utility>
#include <vector>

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

} // namespace tcalc::eval
