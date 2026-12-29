"""Build the CPython binding and its bundled C implementation together."""

from setuptools import Extension, setup

setup(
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
