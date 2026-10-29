# Root orchestration for the independent table implementations.

GO := go
GO_DIR := go
CMAKE := cmake
C_BUILD_DIR := c/build
CPP_BUILD_DIR := cpp/build
RUST_MANIFEST := rust/Cargo.toml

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

.PHONY: fmt vet check clean help
fmt:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; formatting is not ready' >&2; exit 1; }
	$(GO) -C $(GO_DIR) fmt ./...

vet:
	@test -f "$(GO_DIR)/go.mod" || { printf '%s\n' 'table: go/go.mod is missing; vet is not ready' >&2; exit 1; }
	$(GO) -C $(GO_DIR) vet ./...

check: fmt vet test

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
		'fmt         Format the Go implementation' \
		'vet         Run Go vet' \
		'check       Run formatting, vet, and tests' \
		'clean       Remove generated build and coverage artifacts'
