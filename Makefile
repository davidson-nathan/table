# Root orchestration for the independent table implementations.

GO := go
VERBOSE ?= 0
GO_DIR := go
CMAKE := cmake
BUILD_DIR := $(CURDIR)/build
C_BUILD_DIR := $(BUILD_DIR)/c
CPP_BUILD_DIR := $(BUILD_DIR)/cpp
RUST_MANIFEST := rust/Cargo.toml
BINDINGS_DIR := bindings
PYTHON_BINDING_DIR := $(BINDINGS_DIR)/python
JAVASCRIPT_BINDING_DIR := $(BINDINGS_DIR)/javascript
PYTHON_BUILD_DIR := $(BUILD_DIR)/cmake/python
JAVASCRIPT_BUILD_DIR := $(BUILD_DIR)/cmake/javascript
JAVASCRIPT_ASAN_DIR := $(BUILD_DIR)/cmake/javascript-asan
JAVASCRIPT_PACKAGE_DIR := $(BUILD_DIR)/bindings/javascript
PYTHON_PACKAGE_DIR := $(BUILD_DIR)/python
export CARGO_TARGET_DIR := $(BUILD_DIR)/rust
export PYTHONDONTWRITEBYTECODE := 1
PYTHON := python3
NODE := node
# Resolve Node headers from the real executable, not a PATH symlink prefix.
NODE_EXEC := $(shell node -p "process.execPath" 2>/dev/null)
NODE_INCLUDE_DIR := $(if $(NODE_EXEC),$(abspath $(dir $(NODE_EXEC))../include/node))
NPM := npm
TSC := tsc

# Requires each named tool on PATH. Prints every missing tool and fails.
BINDING_TOOL_GUARD = missing=''; for tool in $(1); do command -v "$$tool" >/dev/null 2>&1 || missing="$$missing $$tool"; done; if test -n "$$missing"; then printf 'table: missing binding toolchain:%s\n' "$$missing" >&2; exit 1; fi

.DEFAULT_GOAL := test

.PHONY: all build build-all build-go build-cli build-c build-cpp build-rust
all: test

build: build-all

build-all: build-go build-cli build-c build-cpp build-rust

build-go:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; Go implementation is not ready' >&2; exit 1; }
	$(GO) -C $(GO_DIR) build ./...
	$(GO) build ./cmd/table/...

build-cli:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; Go implementation is not ready' >&2; exit 1; }
	@test -d "cmd/table" || { printf '%s\n' 'table: cmd/table is missing; CLI is not ready' >&2; exit 1; }
	mkdir -p build/bin
	$(GO) build -o build/bin/table ./cmd/table

build-c:
	@test -f "c/CMakeLists.txt" || { printf '%s\n' 'table: c/CMakeLists.txt is missing; C implementation is not ready' >&2; exit 1; }
	$(CMAKE) -S c -B $(C_BUILD_DIR) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(C_BUILD_DIR)

build-cpp:
	@test -f "cpp/CMakeLists.txt" || { printf '%s\n' 'table: cpp/CMakeLists.txt is missing; C++ implementation is not ready' >&2; exit 1; }
	$(CMAKE) -S cpp -B $(CPP_BUILD_DIR) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(CPP_BUILD_DIR)

build-rust:
	@test -f "$(RUST_MANIFEST)" || { printf '%s\n' 'table: rust/Cargo.toml is missing; Rust implementation is not ready' >&2; exit 1; }
	cargo build --manifest-path $(RUST_MANIFEST)

.PHONY: test test-all test-go test-c test-cpp test-rust test-spec
.PHONY: test-spec-go test-spec-c test-spec-cpp test-spec-rust
test: test-all

test-all:
	@$(PYTHON) scripts/test-report.py --make "$(MAKE)" $(if $(filter 1,$(VERBOSE)),--verbose,)

.PHONY: test-native test-c-local test-python-local test-javascript-local
test-native: test-go test-c test-cpp test-rust

test-go:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; Go tests are not ready' >&2; exit 1; }
	@test -n "$$(find "$(GO_DIR)" -type f -name '*_test.go' -print -quit)" || { printf '%s\n' 'table: Go test files are missing; refusing a no-op test result' >&2; exit 1; }
	$(GO) -C $(GO_DIR) test -race -count=1 ./...
	$(GO) test -race -count=1 ./cmd/table/...

test-c:
	@test -f "c/CMakeLists.txt" || { printf '%s\n' 'table: c/CMakeLists.txt is missing; C tests are not ready' >&2; exit 1; }
	@test -n "$$(find c/tests -type f ! -name README.md ! -name CMakeLists.txt -print -quit 2>/dev/null)" || { printf '%s\n' 'table: C test files are missing; refusing a no-op test result' >&2; exit 1; }
	$(CMAKE) -S c -B $(C_BUILD_DIR) -DCMAKE_BUILD_TYPE=Debug
	$(CMAKE) --build $(C_BUILD_DIR)
	ctest --test-dir $(C_BUILD_DIR) --output-on-failure

test-cpp:
	@test -f "cpp/CMakeLists.txt" || { printf '%s\n' 'table: cpp/CMakeLists.txt is missing; C++ tests are not ready' >&2; exit 1; }
	@test -n "$$(find cpp/tests -type f ! -name README.md ! -name CMakeLists.txt -print -quit 2>/dev/null)" || { printf '%s\n' 'table: C++ test files are missing; refusing a no-op test result' >&2; exit 1; }
	$(CMAKE) -S cpp -B $(CPP_BUILD_DIR) -DCMAKE_BUILD_TYPE=Debug
	$(CMAKE) --build $(CPP_BUILD_DIR)
	ctest --test-dir $(CPP_BUILD_DIR) --output-on-failure

test-rust:
	@test -f "$(RUST_MANIFEST)" || { printf '%s\n' 'table: rust/Cargo.toml is missing; Rust tests are not ready' >&2; exit 1; }
	@test -n "$$(find rust -type f -name '*.rs' -print -quit 2>/dev/null)" || { printf '%s\n' 'table: Rust source/test files are missing; refusing a no-op test result' >&2; exit 1; }
	cargo test --manifest-path $(RUST_MANIFEST)

# Runs the language-local specification runners. Each implementation owns its
# runner; this target only invokes and aggregates them.
test-spec: test-spec-go test-spec-c test-spec-cpp test-spec-rust

test-spec-go:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: Go specification runner is not ready' >&2; exit 1; }
	@test -n "$$(find "$(GO_DIR)/tests/spec" -type f ! -name README.md -print -quit 2>/dev/null)" || { printf '%s\n' 'table: Go specification runner is missing; refusing a no-op result' >&2; exit 1; }
	$(GO) -C $(GO_DIR) test ./tests/spec

test-spec-c:
	@test -f "c/CMakeLists.txt" || { printf '%s\n' 'table: C specification runner is not ready' >&2; exit 1; }
	@test -n "$$(find c/tests/spec -type f ! -name README.md ! -name CMakeLists.txt -print -quit 2>/dev/null)" || { printf '%s\n' 'table: C specification runner is missing; refusing a no-op result' >&2; exit 1; }
	$(CMAKE) -S c -B $(C_BUILD_DIR) -DCMAKE_BUILD_TYPE=Debug
	$(CMAKE) --build $(C_BUILD_DIR)
	ctest --test-dir $(C_BUILD_DIR) --output-on-failure -R spec

test-spec-cpp:
	@test -f "cpp/CMakeLists.txt" || { printf '%s\n' 'table: C++ specification runner is not ready' >&2; exit 1; }
	@test -n "$$(find cpp/tests/spec -type f ! -name README.md ! -name CMakeLists.txt -print -quit 2>/dev/null)" || { printf '%s\n' 'table: C++ specification runner is missing; refusing a no-op result' >&2; exit 1; }
	$(CMAKE) -S cpp -B $(CPP_BUILD_DIR) -DCMAKE_BUILD_TYPE=Debug
	$(CMAKE) --build $(CPP_BUILD_DIR)
	ctest --test-dir $(CPP_BUILD_DIR) --output-on-failure -R spec

test-spec-rust:
	@test -f "$(RUST_MANIFEST)" || { printf '%s\n' 'table: Rust specification runner is not ready' >&2; exit 1; }
	@test -n "$$(find rust/tests/spec -type f ! -name README.md ! -name Cargo.toml -print -quit 2>/dev/null)" || { printf '%s\n' 'table: Rust specification runner is missing; refusing a no-op result' >&2; exit 1; }
	cargo test --manifest-path $(RUST_MANIFEST) --test spec

.PHONY: check-binding-toolchains
.PHONY: build-table-abi
.PHONY: build-bindings-python build-bindings-javascript
.PHONY: test-bindings-python test-bindings-javascript
.PHONY: test-bindings-javascript-asan test-bindings-spec
.PHONY: build-bindings test-bindings check-bindings

# Fails, naming every missing tool, when a required binding toolchain is absent.
check-binding-toolchains:
	@$(call BINDING_TOOL_GUARD,python3 python3-config node npm tsc)

build-table-abi:
	$(CMAKE) -S c -B $(C_BUILD_DIR) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(C_BUILD_DIR) --target table_abi

build-bindings-python: build-table-abi
	@$(call BINDING_TOOL_GUARD,python3 python3-config)
	@test -f "$(PYTHON_BINDING_DIR)/CMakeLists.txt" || { printf '%s\n' 'table: bindings/python/CMakeLists.txt is missing; Python binding is not ready' >&2; exit 1; }
	$(CMAKE) -S $(PYTHON_BINDING_DIR) -B $(PYTHON_BUILD_DIR) -DCMAKE_BUILD_TYPE=Release -DTABLE_ABI_BUILD_DIR="$(C_BUILD_DIR)" -DTABLE_PYTHON_PACKAGE_DIR="$(PYTHON_PACKAGE_DIR)/table"
	$(CMAKE) --build $(PYTHON_BUILD_DIR)

build-bindings-javascript: build-table-abi
	@$(call BINDING_TOOL_GUARD,node npm tsc)
	@test -f "$(JAVASCRIPT_BINDING_DIR)/CMakeLists.txt" || { printf '%s\n' 'table: bindings/javascript/CMakeLists.txt is missing; JavaScript binding is not ready' >&2; exit 1; }
	$(PYTHON) -B scripts/stage-bindings.py javascript
	$(CMAKE) -S $(JAVASCRIPT_BINDING_DIR) -B $(JAVASCRIPT_BUILD_DIR) -DCMAKE_BUILD_TYPE=Release -DTABLE_ABI_BUILD_DIR="$(C_BUILD_DIR)" -DTABLE_JS_PACKAGE_DIR="$(JAVASCRIPT_PACKAGE_DIR)" $(if $(NODE_INCLUDE_DIR),-DNODE_INCLUDE_DIR=$(NODE_INCLUDE_DIR))
	$(CMAKE) --build $(JAVASCRIPT_BUILD_DIR)
	$(TSC) -p $(JAVASCRIPT_PACKAGE_DIR)/tsconfig.json
	$(NODE) $(JAVASCRIPT_BINDING_DIR)/scripts/sync-wasm-api.mjs --check
	$(TSC) -p $(JAVASCRIPT_PACKAGE_DIR)/tsconfig.wasm.json

test-bindings-python: build-bindings-python
	@$(call BINDING_TOOL_GUARD,python3 python3-config)
	@test -n "$$(find "$(PYTHON_BINDING_DIR)/tests" -type f -name 'test_*.py' -print -quit 2>/dev/null)" || { printf '%s\n' 'table: Python binding tests are missing; refusing a no-op test result' >&2; exit 1; }
	PYTHONPATH=$(PYTHON_PACKAGE_DIR) $(PYTHON) -B -m unittest discover -s $(PYTHON_BINDING_DIR)/tests

test-bindings-javascript: build-bindings-javascript
	@$(call BINDING_TOOL_GUARD,node npm tsc)
	@test -n "$$(find "$(JAVASCRIPT_BINDING_DIR)/test" -type f -name '*.test.js' -print -quit 2>/dev/null)" || { printf '%s\n' 'table: JavaScript binding tests are missing; refusing a no-op test result' >&2; exit 1; }
	@test -f "$(JAVASCRIPT_BINDING_DIR)/tsconfig.tests.json" || { printf '%s\n' 'table: TypeScript binding tests are missing; refusing a no-op result' >&2; exit 1; }
	$(TSC) -p $(JAVASCRIPT_PACKAGE_DIR)/tsconfig.tests.json
	cd $(JAVASCRIPT_PACKAGE_DIR) && $(NODE) --test test/*.test.js dist-test/test-ts/*.test.js
	$(TSC) -p $(JAVASCRIPT_PACKAGE_DIR)/tsconfig.negative.json
	cd $(JAVASCRIPT_PACKAGE_DIR) && $(NPM) run test:wasm

test-bindings-javascript-asan: build-bindings-javascript
	@$(call BINDING_TOOL_GUARD,node npm)
	@test -f "$(JAVASCRIPT_BINDING_DIR)/package.json" || { printf '%s\n' 'table: bindings/javascript/package.json is missing; JavaScript sanitizer tests are not ready' >&2; exit 1; }
	$(CMAKE) -S $(JAVASCRIPT_BINDING_DIR) -B $(JAVASCRIPT_ASAN_DIR) -DTABLE_ASAN_BUILD=ON -DTABLE_ABI_BUILD_DIR="$(C_BUILD_DIR)" $(if $(NODE_INCLUDE_DIR),-DNODE_INCLUDE_DIR=$(NODE_INCLUDE_DIR))
	$(CMAKE) --build $(JAVASCRIPT_ASAN_DIR)
	TABLE_JS_ASAN_ADDON="$(JAVASCRIPT_ASAN_DIR)/table_node.node" $(NODE) $(JAVASCRIPT_PACKAGE_DIR)/scripts/test-asan.js

test-bindings-spec: build-bindings-python build-bindings-javascript
	@$(call BINDING_TOOL_GUARD,python3 node tsc)
	@test -d tests/fixtures/spec || { printf '%s\n' 'table: tests/fixtures/spec is missing; binding specification tests are not ready' >&2; exit 1; }
	@test -f "$(PYTHON_BINDING_DIR)/tests/test_spec.py" || { printf '%s\n' 'table: Python binding specification tests are missing; refusing a no-op result' >&2; exit 1; }
	@test -f "$(JAVASCRIPT_BINDING_DIR)/test/spec.test.js" || { printf '%s\n' 'table: JavaScript binding specification tests are missing; refusing a no-op result' >&2; exit 1; }
	@test -f "$(JAVASCRIPT_BINDING_DIR)/test-ts/spec.test.ts" || { printf '%s\n' 'table: TypeScript binding specification tests are missing; refusing a no-op result' >&2; exit 1; }
	PYTHONPATH=$(PYTHON_PACKAGE_DIR) $(PYTHON) -B -m unittest discover -s $(PYTHON_BINDING_DIR)/tests -p 'test_spec.py'
	$(MAKE) test-bindings-javascript

# The aggregates require the complete toolchain so no language is skipped.
build-bindings: check-binding-toolchains build-bindings-python build-bindings-javascript

test-bindings: check-binding-toolchains test-bindings-python test-bindings-javascript test-bindings-spec

check-bindings: check-binding-toolchains build-bindings test-bindings

.PHONY: fmt vet check clean help
fmt:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; formatting is not ready' >&2; exit 1; }
	$(GO) -C $(GO_DIR) fmt ./...
	$(GO) fmt ./cmd/table/...

vet:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; vet is not ready' >&2; exit 1; }
	$(GO) -C $(GO_DIR) vet ./...
	$(GO) vet ./cmd/table/...

check: fmt vet test

.PHONY: ci ci-check ci-native ci-package ci-release
# Run CI jobs sequentially because the native and binding builds share build/c.
ci:
	$(MAKE) ci-check
	$(MAKE) ci-release

ci-check:
	$(MAKE) -j1 build-cli vet

# Local host release artifacts and isolated consumer checks.
ci-release: build-bindings-javascript
	bash scripts/ci-release.sh all

ci-package: build-bindings-javascript
	bash scripts/ci-release.sh package

ci-native:
	bash scripts/ci-release.sh native

clean:
	rm -rf build

help:
	@printf '%s\n' \
		'table - multi-format CSV and TSV library' \
		'' \
		'build       Build all four native implementations' \
		'build-cli   Build the table command-line tool into build/bin' \
		'test        Test all four native implementations' \
		'test-spec   Run all language-local specification runners' \
		'build-bindings  Build the Python and unified JavaScript/TypeScript bindings' \
		'test-bindings   Test the Python and unified JavaScript/TypeScript bindings' \
		'check-bindings  Check binding toolchains, then build and test bindings' \
		'fmt         Format the Go implementation' \
		'vet         Run Go vet' \
		'check       Run formatting, vet, and tests' \
		'ci          Simulate CI tests, package checks, and the host native job' \
		'npm-build   Build the JavaScript binding' \
		'npm-test    Test the JavaScript binding' \
		'npm-package Build and verify the npm package' \
		'test-python Test the Python binding' \
		'test-javascript Test the JavaScript binding' \
		'version-test Test version verification' \
		'version-e2e Test version propagation or release artifacts' \
		'test-cli    Run CLI tests' \
		'clean       Remove generated build and coverage artifacts'

# Local suites used by the test report.
test-c-local: test-c

test-python-local: build-c build-bindings-python test-bindings-python

test-javascript-local: build-bindings-javascript test-bindings-javascript

.PHONY: version-test
version-test: ## Test release version verification
	python3 -B scripts/test-release-artifacts.py

# Verify the artifacts produced by the existing release workflow.
.PHONY: version-e2e
version-e2e: version-test ## Verify release artifacts against RELEASE_TAG
	@test -n "$(RELEASE_TAG)" && test -n "$(ARTIFACT_DIR)" || { echo "Usage: make version-e2e RELEASE_TAG=vX.Y.Z ARTIFACT_DIR=path"; exit 2; }
	python3 -B scripts/check-release-artifacts.py table "$(RELEASE_TAG)" "$(ARTIFACT_DIR)"

# Common binding and npm entry points.
.PHONY: npm-build npm-test npm-package test-python test-javascript test-cli
npm-build: build-bindings-javascript ## Build the JavaScript binding

npm-test: test-bindings-javascript ## Run JavaScript and TypeScript binding tests

# The package check packs and installs the tarball in a temporary consumer.
npm-package: ci-package ## Build and verify the npm package

test-python: test-bindings-python ## Run Python binding tests

test-javascript: test-bindings-javascript ## Run JavaScript and TypeScript binding tests

test-cli: ## Run CLI tests
	$(GO) test ./cmd/table/...

.PHONY: build-wasm test-bindings-javascript-wasm
test-bindings-javascript-wasm: build-bindings-javascript
	cd $(JAVASCRIPT_PACKAGE_DIR) && $(NPM) run test:wasm

build-wasm: build-bindings-javascript
	$(NODE) $(JAVASCRIPT_BINDING_DIR)/scripts/sync-wasm-api.mjs --check
	emcc $(JAVASCRIPT_BINDING_DIR)/wasm/bridge.c c/src/table.c c/src/table_alloc.c c/src/table_abi.c -Ic/include -Ic/src -O2 -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web,worker -sALLOW_MEMORY_GROWTH=1 -sWASM_BIGINT=1 -sFILESYSTEM=0 -sDYNAMIC_EXECUTION=0 -sEXPORTED_FUNCTIONS=@$(JAVASCRIPT_BINDING_DIR)/wasm/exports.json -o $(JAVASCRIPT_PACKAGE_DIR)/lib/portable/table_wasm.mjs
	$(TSC) -p $(JAVASCRIPT_PACKAGE_DIR)/tsconfig.wasm.json
