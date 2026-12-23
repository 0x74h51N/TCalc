# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.24)

project(tcalc_native LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(Python3 REQUIRED COMPONENTS Interpreter Development.Module)
find_package(Boost 1.90 REQUIRED CONFIG)

# Prefer the pybind11 that is installed into the active Python environment (venv).
execute_process(
  COMMAND "${Python3_EXECUTABLE}" -m pybind11 --cmakedir
  OUTPUT_VARIABLE PYBIND11_CMAKE_DIR
  OUTPUT_STRIP_TRAILING_WHITESPACE
  RESULT_VARIABLE PYBIND11_CMAKE_DIR_RESULT
)
if(PYBIND11_CMAKE_DIR_RESULT EQUAL 0 AND EXISTS "${PYBIND11_CMAKE_DIR}")
  list(PREPEND CMAKE_PREFIX_PATH "${PYBIND11_CMAKE_DIR}")
endif()

find_package(pybind11 CONFIG REQUIRED)

# Implicit conversions show at build time, not first in the pre-push tidy
set(TCALC_WARNINGS -Wall -Wextra -Wconversion -Wsign-conversion -Wold-style-cast)

add_library(calc_core STATIC
  lib/calc/arithmetic.cpp
  lib/calc/number_theory.cpp
  lib/calc/transcendental.cpp
  lib/calc/trig.cpp
  lib/calc/combinatorics.cpp
  lib/calc/statistic.cpp
  lib/collection/collection.cpp
  lib/eval/eval.cpp
  lib/eval/exact.cpp
  lib/eval/literal.cpp
  lib/eval/closed_forms.cpp
  lib/eval/deadline.cpp
  lib/parser/parser.cpp
)
target_include_directories(calc_core PUBLIC
  "${CMAKE_CURRENT_LIST_DIR}/lib"
)
target_link_libraries(calc_core PUBLIC Boost::headers)
target_compile_options(calc_core PRIVATE ${TCALC_WARNINGS})

add_executable(native_tests
  tests/main.cpp
  tests/unit/test_arithmetic.cpp
  tests/unit/test_rational.cpp
  tests/unit/test_transcendental.cpp
  tests/unit/test_trig.cpp
  tests/unit/test_combinatorics.cpp
  tests/unit/test_ops.cpp
  tests/unit/test_eval.cpp
  tests/smoke/smoke_stress.cpp
  tests/unit/test_parser.cpp
  tests/unit/test_collection.cpp
  tests/unit/test_statistic.cpp
  tests/unit/test_number_theory.cpp
  tests/test_test_helpers.cpp
)
target_include_directories(native_tests PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/tests"
  "${CMAKE_CURRENT_LIST_DIR}/lib"
)
target_link_libraries(native_tests PRIVATE calc_core)
target_compile_options(native_tests PRIVATE ${TCALC_WARNINGS})

# A dev tool: built on demand by scripts/native_probe (make native-probe), never by default
add_executable(native_probe EXCLUDE_FROM_ALL tools/probe/main.cpp tools/probe/boost_table.cpp)
target_include_directories(native_probe PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/lib"
  "${CMAKE_CURRENT_LIST_DIR}/tools/probe"
)
target_link_libraries(native_probe PRIVATE calc_core)
target_compile_options(native_probe PRIVATE ${TCALC_WARNINGS})

enable_testing()
add_test(NAME native_tests_quiet COMMAND native_tests --quiet)

pybind11_add_module(calc_native
  python/module.cpp
  python/bindings/bind_bigreal.cpp
  python/bindings/bind_bigint.cpp
  python/bindings/bind_bigcomplex.cpp
  python/bindings/bind_rational.cpp
  python/bindings/bind_angle_unit.cpp
  python/bindings/bind_parser.cpp
  python/bindings/bind_collection.cpp
  python/bindings/bind_eval.cpp
)
target_include_directories(calc_native PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/python/include"
  "${CMAKE_CURRENT_LIST_DIR}/lib"
)
target_link_libraries(calc_native PRIVATE calc_core)
target_compile_options(calc_native PRIVATE ${TCALC_WARNINGS})


set_target_properties(calc_native PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.."
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.."
  PREFIX ""
)
