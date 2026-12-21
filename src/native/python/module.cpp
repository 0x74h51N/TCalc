/*
 * TCalc - High-performance native scientific calculator
 * Copyright (C) 2025 Tahsin Önemli
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <pybind11/pybind11.h>

#include "bindings.hpp"
#include "calc/pub/calculator.hpp"

namespace py = pybind11;

PYBIND11_MODULE(calc_native, m) {
    m.doc() = "Calculator core exposed from C++ via pybind11";
    py::register_exception<CalculatorError>(m, "CalculatorError");

    bind_bigreal(m);
    bind_bigcomplex(m);
    bind_rational(m);
    // Before Collection and eval, whose signatures take and return a BigInt.
    bind_bigint(m);

    bind_angle_unit(m);
    // Collection must register before Calculator: the reduction methods
    // (mean/min/max/median) take/return Collection, so its py type must exist
    // when those signatures are bound (else stubgen emits raw C++ types).
    bind_collection(m);
    bind_parser(m);
    // apply() dispatches through OpId onto Calculator/AngleUnit/OpSpec, all bound
    // above; its exception translator also takes over CalculatorError (registered
    // at the top of this function), so it must come last.
    bind_eval(m);
}
