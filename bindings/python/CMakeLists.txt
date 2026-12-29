cmake_minimum_required(VERSION 3.16)
project(table_python C)

find_package(Python3 REQUIRED COMPONENTS Development.Module)
get_filename_component(TABLE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(TABLE_ABI_BUILD_DIR "${TABLE_ROOT}/build/c" CACHE PATH "C ABI build directory")
set(TABLE_PYTHON_PACKAGE_DIR "${TABLE_ROOT}/build/python/table" CACHE PATH "Python package output")
find_library(TABLE_ABI_LIBRARY
    NAMES table_abi
    HINTS "${TABLE_ABI_BUILD_DIR}")
if(NOT TABLE_ABI_LIBRARY)
    message(FATAL_ERROR "table_abi shared library not found; build c/ first")
endif()

Python3_add_library(_table MODULE src/table_module.c src/table_py.c)
get_filename_component(TABLE_ABI_LIBRARY_DIR "${TABLE_ABI_LIBRARY}" DIRECTORY)
file(MAKE_DIRECTORY "${TABLE_PYTHON_PACKAGE_DIR}")
configure_file(table/__init__.py "${TABLE_PYTHON_PACKAGE_DIR}/__init__.py" COPYONLY)
configure_file(table/py.typed "${TABLE_PYTHON_PACKAGE_DIR}/py.typed" COPYONLY)
target_compile_features(_table PRIVATE c_std_11)
target_compile_options(_table PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(_table PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../c/include")
target_link_libraries(_table PRIVATE "${TABLE_ABI_LIBRARY}")
set_target_properties(_table PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${TABLE_PYTHON_PACKAGE_DIR}"
    BUILD_RPATH "${TABLE_ABI_LIBRARY_DIR}")
