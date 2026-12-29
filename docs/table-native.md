# Native SDK installation

The release SDK includes C and C++ static libraries and the shared C ABI
library. The checksum-verifying installer supports Linux and macOS on x64 and
ARM64. Obtain `install.sh` from the desired release or repository and run

```sh
sh install.sh --version v0.2.0 --prefix "$HOME/.local"
```

Omit `--version` to use the latest release. The default prefix is
`/usr/local`. The installer places libraries in `PREFIX/lib`. The archive contains libraries and a license. Obtain the matching headers
from `c/include/` and `cpp/include/` in the repository at the same release
tag, and add their directories to your compiler's search path.

For example, with the C headers in `$HOME/.local/include` and a C source file
named `example.c`, link the static C library with

```sh
cc -std=c11 -I "$HOME/.local/include" example.c -L "$HOME/.local/lib" -ltable_c -o example
```

For C++, use a C++17 compiler and link `table_cpp`. See the
[C guide](languages/c.md) and [C++ guide](languages/cpp.md) for examples.
