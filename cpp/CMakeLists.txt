cmake_minimum_required(VERSION 3.16)
project(table_cpp VERSION 0.1.0 LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(table_cpp STATIC src/table.cpp)
target_include_directories(table_cpp PUBLIC include)
if(MSVC)
  target_compile_options(table_cpp PRIVATE /W4 /WX)
else()
  target_compile_options(table_cpp PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

if(BUILD_TESTING)
  add_executable(table_api_contract tests/unit/table_api_contract.cpp)
  target_link_libraries(table_api_contract PRIVATE table_cpp)
  if(MSVC)
    target_compile_options(table_api_contract PRIVATE /W4 /WX)
  else()
    target_compile_options(table_api_contract PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()

  add_executable(table_cpp_unit tests/unit/table_tests.cpp)
  target_link_libraries(table_cpp_unit PRIVATE table_cpp)
  if(MSVC)
    target_compile_options(table_cpp_unit PRIVATE /W4 /WX)
  else()
    target_compile_options(table_cpp_unit PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  add_test(NAME table_cpp_unit COMMAND table_cpp_unit)
  set_tests_properties(table_cpp_unit PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

  add_executable(table_cpp_spec tests/spec/spec_runner.cpp)
  target_link_libraries(table_cpp_spec PRIVATE table_cpp)
  if(MSVC)
    target_compile_options(table_cpp_spec PRIVATE /W4 /WX)
  else()
    target_compile_options(table_cpp_spec PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
  add_test(NAME table_cpp_spec COMMAND table_cpp_spec
    "${CMAKE_CURRENT_SOURCE_DIR}/../tests/fixtures/spec")
  set_tests_properties(table_cpp_spec PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")

  foreach(target IN ITEMS lexer parser marshal)
    add_executable(table_cpp_fuzz_${target} fuzz/fuzz_replay.cpp)
    target_link_libraries(table_cpp_fuzz_${target} PRIVATE table_cpp)
    target_compile_definitions(table_cpp_fuzz_${target} PRIVATE
      TABLE_FUZZ_KIND_${target}=1)
    if(MSVC)
      target_compile_options(table_cpp_fuzz_${target} PRIVATE /W4 /WX)
    else()
      target_compile_options(table_cpp_fuzz_${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME table_cpp_fuzz_${target}
      COMMAND table_cpp_fuzz_${target}
        "${CMAKE_CURRENT_SOURCE_DIR}/../tests/fixtures/fuzz/${target}")
    set_tests_properties(table_cpp_fuzz_${target} PROPERTIES
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.." TIMEOUT 30)
  endforeach()
endif()
