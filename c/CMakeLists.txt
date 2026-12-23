cmake_minimum_required(VERSION 3.16)
project(table_c VERSION 0.1.0 LANGUAGES C)

include(CTest)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(table_c STATIC
    src/table.c
    src/table_alloc.c
)
set_target_properties(table_c PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(table_c PUBLIC include PRIVATE src)
target_compile_definitions(table_c PRIVATE TABLE_ENABLE_TEST_HOOKS)
if(MSVC)
    target_compile_options(table_c PRIVATE /W4 /WX)
else()
    target_compile_options(table_c PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_library(table_abi SHARED src/table_abi.c)
target_include_directories(table_abi PUBLIC include)
target_link_libraries(table_abi PRIVATE table_c)
target_compile_definitions(table_abi PRIVATE TABLE_ABI_BUILD)
set_target_properties(table_abi PROPERTIES
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES)
if(MSVC)
    target_compile_options(table_abi PRIVATE /W4 /WX)
else()
    target_compile_options(table_abi PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND UNIX AND NOT APPLE)
    target_link_options(table_abi PRIVATE "LINKER:--exclude-libs,ALL")
endif()

if(BUILD_TESTING)
    add_executable(table_c_unit tests/unit/test_table.c)
    target_include_directories(table_c_unit PRIVATE src)
    target_compile_definitions(table_c_unit PRIVATE TABLE_ENABLE_TEST_HOOKS)
    target_link_libraries(table_c_unit PRIVATE table_c)
    if(NOT MSVC)
        target_compile_options(table_c_unit PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME table_c_unit COMMAND table_c_unit)
    set_tests_properties(table_c_unit PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/..")

    add_executable(table_c_abi_unit tests/unit/test_abi.c)
    target_link_libraries(table_c_abi_unit PRIVATE table_abi)
    if(NOT MSVC)
        target_compile_options(table_c_abi_unit PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME table_c_abi COMMAND table_c_abi_unit)
    set_tests_properties(table_c_abi PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/..")

    add_executable(table_c_spec tests/spec/spec_runner.c)
    target_link_libraries(table_c_spec PRIVATE table_c)
    if(NOT MSVC)
        target_compile_options(table_c_spec PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME table_c_spec
        COMMAND table_c_spec "${CMAKE_SOURCE_DIR}/../tests/fixtures/spec")
    set_tests_properties(table_c_spec PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/..")

    foreach(target IN ITEMS lexer parser marshal)
        add_executable(table_c_fuzz_${target} fuzz/fuzz_${target}.c fuzz/fuzz_common.c)
        target_include_directories(table_c_fuzz_${target} PRIVATE src fuzz)
        target_link_libraries(table_c_fuzz_${target} PRIVATE table_c)
        if(NOT MSVC)
            target_compile_options(table_c_fuzz_${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
        endif()
        add_test(NAME table_c_fuzz_${target}
            COMMAND table_c_fuzz_${target}
                "${CMAKE_SOURCE_DIR}/../tests/fixtures/fuzz/${target}")
        set_tests_properties(table_c_fuzz_${target} PROPERTIES
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/.." TIMEOUT 30)
    endforeach()
endif()
