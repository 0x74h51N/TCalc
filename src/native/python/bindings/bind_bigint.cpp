#include <pybind11/pybind11.h>

#include <string>

#include "bindings.hpp"
#include "types.hpp"

namespace py = pybind11;

void bind_bigint(py::module_ &m) {
    using B = BigInt;

    // Every digit: a BigInt is exact, so its text is never cut.
    py::class_<B>(m, "BigInt")
        .def(py::init<const std::string &>(), py::arg("text"))
        .def("__str__", [](const B &v) { return v.str(); })
        .def("__repr__", [](const B &v) { return "BigInt(\"" + v.str() + "\")"; });
}
