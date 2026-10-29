# table Rust implementation

This directory will own the independent native Rust implementation. It must
not call the C ABI or depend on the C, C++, or Go implementations for table
behavior.

The Cargo manifest, source, tests, local specification runner, and fuzz
harnesses are added by the native implementation plan. No Rust parser source
exists yet.

Last reviewed: 2026-09-04
