# Root orchestration for the independent table implementations.

GO := go
GO_DIR := go
CMAKE := cmake
C_BUILD_DIR := c/build
CPP_BUILD_DIR := cpp/build
RUST_MANIFEST := rust/Cargo.toml
BINDINGS_DIR := bindings
PYTHON_BINDING_DIR := $(BINDINGS_DIR)/python
JAVASCRIPT_BINDING_DIR := $(BINDINGS_DIR)/javascript
PYTHON_BUILD_DIR := $(PYTHON_BINDING_DIR)/build
JAVASCRIPT_BUILD_DIR := $(JAVASCRIPT_BINDING_DIR)/build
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

.PHONY: all build build-all build-go build-c build-cpp build-rust
all: test

build: build-all

build-all: build-go build-c build-cpp build-rust

build-go:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; Go implementation is not ready' >&2; exit 1; }
	$(GO) -C $(GO_DIR) build ./...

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

test-all: test-go test-c test-cpp test-rust

test-go:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; Go tests are not ready' >&2; exit 1; }
	@test -n "$$(find "$(GO_DIR)" -type f -name '*_test.go' -print -quit)" || { printf '%s\n' 'table: Go test files are missing; refusing a no-op test result' >&2; exit 1; }
	$(GO) -C $(GO_DIR) test -race -count=1 ./...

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
.PHONY: build-bindings-python build-bindings-javascript
.PHONY: test-bindings-python test-bindings-javascript
.PHONY: test-bindings-javascript-asan test-bindings-spec
.PHONY: build-bindings test-bindings check-bindings

# Fails, naming every missing tool, when a required binding toolchain is absent.
check-binding-toolchains:
	@$(call BINDING_TOOL_GUARD,python3 python3-config node npm tsc)

build-bindings-python:
	@$(call BINDING_TOOL_GUARD,python3 python3-config)
	@test -f "$(PYTHON_BINDING_DIR)/CMakeLists.txt" || { printf '%s\n' 'table: bindings/python/CMakeLists.txt is missing; Python binding is not ready' >&2; exit 1; }
	$(CMAKE) -S $(PYTHON_BINDING_DIR) -B $(PYTHON_BUILD_DIR) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(PYTHON_BUILD_DIR)

build-bindings-javascript:
	@$(call BINDING_TOOL_GUARD,node npm tsc)
	@test -f "$(JAVASCRIPT_BINDING_DIR)/CMakeLists.txt" || { printf '%s\n' 'table: bindings/javascript/CMakeLists.txt is missing; JavaScript binding is not ready' >&2; exit 1; }
	$(CMAKE) -S c -B $(C_BUILD_DIR) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(C_BUILD_DIR) --target table_abi
	$(CMAKE) -S $(JAVASCRIPT_BINDING_DIR) -B $(JAVASCRIPT_BUILD_DIR) -DCMAKE_BUILD_TYPE=Release $(if $(NODE_INCLUDE_DIR),-DNODE_INCLUDE_DIR=$(NODE_INCLUDE_DIR))
	$(CMAKE) --build $(JAVASCRIPT_BUILD_DIR)
	$(TSC) -p $(JAVASCRIPT_BINDING_DIR)/tsconfig.json

test-bindings-python:
	@$(call BINDING_TOOL_GUARD,python3 python3-config)
	@test -n "$$(find "$(PYTHON_BINDING_DIR)/tests" -type f -name 'test_*.py' -print -quit 2>/dev/null)" || { printf '%s\n' 'table: Python binding tests are missing; refusing a no-op test result' >&2; exit 1; }
	PYTHONPATH=$(PYTHON_BINDING_DIR) $(PYTHON) -m unittest discover -s $(PYTHON_BINDING_DIR)/tests

test-bindings-javascript:
	@$(call BINDING_TOOL_GUARD,node npm tsc)
	@test -n "$$(find "$(JAVASCRIPT_BINDING_DIR)/test" -type f -name '*.test.js' -print -quit 2>/dev/null)" || { printf '%s\n' 'table: JavaScript binding tests are missing; refusing a no-op test result' >&2; exit 1; }
	@test -f "$(JAVASCRIPT_BINDING_DIR)/tsconfig.tests.json" || { printf '%s\n' 'table: TypeScript binding tests are missing; refusing a no-op result' >&2; exit 1; }
	$(NPM) --prefix $(JAVASCRIPT_BINDING_DIR) test

test-bindings-javascript-asan:
	@$(call BINDING_TOOL_GUARD,node npm)
	@test -f "$(JAVASCRIPT_BINDING_DIR)/package.json" || { printf '%s\n' 'table: bindings/javascript/package.json is missing; JavaScript sanitizer tests are not ready' >&2; exit 1; }
	$(NPM) --prefix $(JAVASCRIPT_BINDING_DIR) run test:asan

test-bindings-spec:
	@$(call BINDING_TOOL_GUARD,python3 node tsc)
	@test -d tests/fixtures/spec || { printf '%s\n' 'table: tests/fixtures/spec is missing; binding specification tests are not ready' >&2; exit 1; }
	@test -f "$(PYTHON_BINDING_DIR)/tests/test_spec.py" || { printf '%s\n' 'table: Python binding specification tests are missing; refusing a no-op result' >&2; exit 1; }
	@test -f "$(JAVASCRIPT_BINDING_DIR)/test/spec.test.js" || { printf '%s\n' 'table: JavaScript binding specification tests are missing; refusing a no-op result' >&2; exit 1; }
	@test -f "$(JAVASCRIPT_BINDING_DIR)/test-ts/spec.test.ts" || { printf '%s\n' 'table: TypeScript binding specification tests are missing; refusing a no-op result' >&2; exit 1; }
	PYTHONPATH=$(PYTHON_BINDING_DIR) $(PYTHON) -m unittest discover -s $(PYTHON_BINDING_DIR)/tests -p 'test_spec.py'
	$(NPM) --prefix $(JAVASCRIPT_BINDING_DIR) test

# The aggregates require the complete toolchain so no language is skipped.
build-bindings: check-binding-toolchains build-bindings-python build-bindings-javascript

test-bindings: check-binding-toolchains test-bindings-python test-bindings-javascript test-bindings-spec

check-bindings: check-binding-toolchains build-bindings test-bindings

.PHONY: fmt vet check clean help
fmt:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; formatting is not ready' >&2; exit 1; }
	$(GO) -C $(GO_DIR) fmt ./...

vet:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; vet is not ready' >&2; exit 1; }
	$(GO) -C $(GO_DIR) vet ./...

check: fmt vet test

.PHONY: ci ci-test ci-native ci-package
# Run CI jobs sequentially because the native and binding builds share c/build.
ci:
	$(MAKE) ci-test
	$(MAKE) ci-native

ci-test:
	$(MAKE) -j1 test check-bindings
	$(MAKE) ci-package

# Exercise the packed addon without installing a package or accessing a registry.
ci-package:
	@set -eu; \
		tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
		$(NPM) pack ./$(JAVASCRIPT_BINDING_DIR) --offline --pack-destination "$$tmp"; \
		set -- "$$tmp"/*.tgz; test "$$#" -eq 1 && test -s "$$1"; \
		mkdir "$$tmp/unpacked"; tar -xzf "$$1" -C "$$tmp/unpacked"; \
		$(NODE) -e 'if (require(process.argv[1]).abiVersion() !== "1.0") process.exit(1)' "$$tmp/unpacked/package"; \
		if command -v sha256sum >/dev/null 2>&1; then \
			sha256sum "$$1" > "$$1.sha256"; sha256sum -c "$$1.sha256"; \
		else \
			shasum -a 256 "$$1" > "$$1.sha256"; shasum -a 256 -c "$$1.sha256"; \
		fi

# Validate the native archive for the host. CI runs its full OS matrix.
ci-native:
	$(MAKE) -j1 build-c build-cpp build-bindings-python test-bindings-python
	@set -eu; \
		tmp=$$(mktemp -d); trap 'rm -rf "$$tmp"' EXIT; \
		case $$(uname -s) in Darwin) os=macos; ext=dylib ;; Linux) os=linux; ext=so ;; *) echo 'table: unsupported native platform' >&2; exit 1 ;; esac; \
		case $$(uname -m) in x86_64|amd64) arch=x64 ;; aarch64|arm64) arch=arm64 ;; *) echo 'table: unsupported architecture' >&2; exit 1 ;; esac; \
		mkdir -p "$$tmp/native/lib"; \
		cp LICENSE "$$tmp/native/"; \
		cp "$(C_BUILD_DIR)/libtable_c.a" "$(C_BUILD_DIR)/libtable_abi.$$ext" "$(CPP_BUILD_DIR)/libtable_cpp.a" "$$tmp/native/lib/"; \
		tar -czf "$$tmp/table-$$os-$$arch.tar.gz" -C "$$tmp/native" .; \
		tar -tzf "$$tmp/table-$$os-$$arch.tar.gz"; \
		sh scripts/test-install.sh "$$tmp/table-$$os-$$arch.tar.gz"

clean:
	rm -rf coverage.out coverage.html $(C_BUILD_DIR) $(CPP_BUILD_DIR)
	@if test -f "$(GO_DIR)/go.mod"; then $(GO) -C $(GO_DIR) clean ./...; fi
	@if test -f "$(RUST_MANIFEST)"; then cargo clean --manifest-path $(RUST_MANIFEST); fi

help:
	@printf '%s\n' \
		'table - multi-format CSV and TSV library' \
		'' \
		'build       Build all four native implementations' \
		'test        Test all four native implementations' \
		'test-spec   Run all language-local specification runners' \
		'build-bindings  Build the Python and unified JavaScript/TypeScript bindings' \
		'test-bindings   Test the Python and unified JavaScript/TypeScript bindings' \
		'check-bindings  Check binding toolchains, then build and test bindings' \
		'fmt         Format the Go implementation' \
		'vet         Run Go vet' \
		'check       Run formatting, vet, and tests' \
		'ci          Simulate CI tests, package checks, and the host native job' \
		'clean       Remove generated build and coverage artifacts'
