# table C implementation

This directory will own the independent native C implementation and, later,
the versioned C ABI. It must not depend on the C++, Rust, or Go implementations.

The CMake project, public headers, source, tests, local specification runner,
and fuzz harnesses are added by the native implementation plan. No C parser or
ABI source exists yet.

Last reviewed: 2026-09-04
