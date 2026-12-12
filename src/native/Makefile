.PHONY: configure build test ctest clean release probe
.PHONY: cpp-format cpp-format-check cpp-tidy cpp-tidy-diff

ROOT := ../..
BUILD_DIR := build/native
BUILD_TYPE ?= Debug
PYTHON := $(ROOT)/.venv/bin/python
# clang-format and clang-tidy come pinned with the venv (pyproject dev extra), same as CI
CLANG_FORMAT := $(ROOT)/.venv/bin/clang-format
CLANG_TIDY := $(ROOT)/.venv/bin/clang-tidy
TEST_ARGS ?= --quiet
STUBS_DIR := $(ROOT)/stubs

CPP_FORMAT_FILES := $(shell find $(ROOT)/src/native -type f \( -name "*.cpp" -o -name "*.hpp" -o -name "*.h" \) -not -path "*/$(BUILD_DIR)/*" -print)
CPP_TIDY_WARNS := -warnings-as-errors=clang-analyzer-core-*,clang-analyzer-cplusplus-*,clang-analyzer-deadcode.*,bugprone-*,cppcoreguidelines-*,performance-*

configure:
	rm -f $(ROOT)/src/calc_native*.so
	cmake -S . -B $(BUILD_DIR) -G Ninja \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
		-DPython3_EXECUTABLE="$(PYTHON)"

build: configure
	cmake --build $(BUILD_DIR) -j
	PYTHONPATH=$(ROOT)/src $(PYTHON) -m pybind11_stubgen calc_native -o $(STUBS_DIR)

test: build
	$(BUILD_DIR)/native_tests $(TEST_ARGS)

# No configure: it deletes the built module, and the probe needs only the build tree
probe:
	cmake --build $(BUILD_DIR) --target native_probe

ctest:
	$(BUILD_DIR)/native_tests $(TEST_ARGS)

release:
	$(MAKE) test BUILD_TYPE=Release

clean:
	rm -rf $(BUILD_DIR)

cpp-format:
	@[ -x $(CLANG_FORMAT) ] || (echo "clang-format not found in .venv, run make install"; exit 1)
	$(CLANG_FORMAT) -i $(CPP_FORMAT_FILES)

cpp-format-check:
	@[ -x $(CLANG_FORMAT) ] || (echo "clang-format not found in .venv, run make install"; exit 1)
	@$(CLANG_FORMAT) --dry-run --Werror $(CPP_FORMAT_FILES)

BASE_REF ?= origin/master
# The drivers come with the pinned clang-tidy; files past the header filter of .clang-tidy are not reported
TIDY_ARGS := -clang-tidy-binary $(abspath $(CLANG_TIDY)) -config-file=$(CURDIR)/.clang-tidy \
	-extra-arg=-w -quiet -j $(shell nproc) $(CPP_TIDY_WARNS)

$(BUILD_DIR)/compile_commands.json:
	$(MAKE) configure

cpp-tidy: $(BUILD_DIR)/compile_commands.json
	$(dir $(CLANG_TIDY))run-clang-tidy.py -p $(BUILD_DIR) $(TIDY_ARGS) '/src/native/(lib|python)/'

# Only the lines the branch changed since it left BASE_REF
cpp-tidy-diff: SHELL := /bin/bash
cpp-tidy-diff: .SHELLFLAGS := -o pipefail -c
cpp-tidy-diff: $(BUILD_DIR)/compile_commands.json
	git diff -U0 --relative $(BASE_REF)...HEAD -- lib python \
		| $(dir $(CLANG_TIDY))clang-tidy-diff.py -p1 -regex '(lib|python)/.*' -only-check-in-db \
			-path $(BUILD_DIR) $(TIDY_ARGS)

stub-gen: $(SO_FILE)
	PYTHONPATH=$(ROOT)/src $(PYTHON) -m pybind11_stubgen calc_native -o $(STUBS_DIR)
