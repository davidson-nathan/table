cmake_minimum_required(VERSION 3.16)
project(table_python C)

find_package(Python3 REQUIRED COMPONENTS Development.Module)
find_library(TABLE_ABI_LIBRARY
    NAMES table_abi
    HINTS "${CMAKE_CURRENT_SOURCE_DIR}/../../c/build")
if(NOT TABLE_ABI_LIBRARY)
    message(FATAL_ERROR "table_abi shared library not found; build c/ first")
endif()

Python3_add_library(_table MODULE src/table_module.c src/table_py.c)
target_compile_features(_table PRIVATE c_std_11)
target_compile_options(_table PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(_table PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../c/include")
target_link_libraries(_table PRIVATE "${TABLE_ABI_LIBRARY}")
set_target_properties(_table PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/table"
    BUILD_RPATH "${CMAKE_CURRENT_SOURCE_DIR}/../../c/build")
