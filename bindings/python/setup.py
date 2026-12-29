"""Build the CPython binding and its bundled C implementation together."""

from pathlib import Path

from setuptools import Extension, setup

# Local builds keep setuptools metadata and intermediates in the repository build
# directory. An unpacked source distribution retains setuptools' normal defaults.
root = Path(__file__).resolve().parents[2]
options = {}
if (root / "Makefile").is_file() and Path(__file__).resolve().parent == root / "bindings/python":
    build = root / "build/python/setuptools"
    metadata = root / "build/python/metadata"
    metadata.mkdir(parents=True, exist_ok=True)
    options = {"build": {"build_base": str(build)}, "egg_info": {"egg_base": str(metadata)}}

setup(
    options=options,
    ext_modules=[
        Extension(
            "table._table",
            sources=[
                "src/table_module.c",
                "src/table_py.c",
                "csrc/table.c",
                "csrc/table_alloc.c",
                "csrc/table_abi.c",
            ],
            include_dirs=["csrc"],
            depends=["src/table_py.h", "csrc/table.h", "csrc/table_abi.h", "csrc/table_internal.h"],
            define_macros=[("TABLE_ABI_BUILD", "1")],
        )
    ]
)
