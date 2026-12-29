cmake_minimum_required(VERSION 3.16)
project(table_javascript C)

get_filename_component(TABLE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(TABLE_ABI_BUILD_DIR "${TABLE_ROOT}/build/c" CACHE PATH "C ABI build directory")
set(TABLE_JS_PACKAGE_DIR "${TABLE_ROOT}/build/bindings/javascript" CACHE PATH "JavaScript package output")

# NODE_INCLUDE_DIR may be supplied as a cache variable (-DNODE_INCLUDE_DIR=...)
# or as an environment variable. When neither is set, the include directory is
# derived from the installed Node.js executable as <dir-of-exec>/../include/node,
# and find_path is the final fallback.
if(NOT NODE_INCLUDE_DIR AND DEFINED ENV{NODE_INCLUDE_DIR})
    set(NODE_INCLUDE_DIR "$ENV{NODE_INCLUDE_DIR}" CACHE PATH "Node.js include directory")
endif()
if(NOT NODE_INCLUDE_DIR)
    execute_process(
        COMMAND node -p "process.execPath"
        OUTPUT_VARIABLE TABLE_NODE_EXECUTABLE
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE TABLE_NODE_QUERY_RESULT)
    if(TABLE_NODE_QUERY_RESULT EQUAL 0 AND TABLE_NODE_EXECUTABLE)
        get_filename_component(TABLE_NODE_BIN_DIR "${TABLE_NODE_EXECUTABLE}" DIRECTORY)
        set(TABLE_NODE_INCLUDE_HINT "${TABLE_NODE_BIN_DIR}/../include/node")
    endif()
endif()
find_path(NODE_INCLUDE_DIR node_api.h
    HINTS "${TABLE_NODE_INCLUDE_HINT}" "$ENV{NODE_INCLUDE_DIR}" /usr/include/node /usr/local/include/node /usr/include/nodejs/src)
if(NOT NODE_INCLUDE_DIR OR NOT EXISTS "${NODE_INCLUDE_DIR}/node_api.h")
    message(FATAL_ERROR
        "Node.js headers not found: node_api.h is missing. "
        "Pass -DNODE_INCLUDE_DIR=<dir> (the directory containing node_api.h, "
        "for example <node-prefix>/include/node) or set the NODE_INCLUDE_DIR environment variable.")
endif()
find_library(TABLE_ABI_LIBRARY
    NAMES table_abi
    HINTS "${TABLE_ABI_BUILD_DIR}"
    REQUIRED)

add_library(table_node MODULE src/addon.c src/table_js.c)
target_compile_features(table_node PRIVATE c_std_11)
target_compile_options(table_node PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(table_node PRIVATE NODE_GYP_MODULE_NAME=table_node)
target_include_directories(table_node PRIVATE
    "${NODE_INCLUDE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../c/include")
target_link_libraries(table_node PRIVATE "${TABLE_ABI_LIBRARY}")
if(APPLE)
    # Node supplies N-API symbols when it loads the module.
    target_link_options(table_node PRIVATE "LINKER:-undefined,dynamic_lookup")
endif()
if(TABLE_ASAN_BUILD)
    target_compile_options(table_node PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(table_node PRIVATE -fsanitize=address,undefined)
    set(TABLE_NODE_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")
    get_filename_component(TABLE_NODE_RPATH "${TABLE_ABI_LIBRARY}" DIRECTORY)
else()
    set(TABLE_NODE_OUTPUT_DIR "${TABLE_JS_PACKAGE_DIR}/lib")
    if(APPLE)
        set(TABLE_NODE_RPATH "@loader_path")
    else()
        set(TABLE_NODE_RPATH "$ORIGIN")
    endif()
endif()
set_target_properties(table_node PROPERTIES
    PREFIX ""
    SUFFIX ".node"
    LIBRARY_OUTPUT_DIRECTORY "${TABLE_NODE_OUTPUT_DIR}"
    BUILD_RPATH "${TABLE_NODE_RPATH}"
    INSTALL_RPATH "${TABLE_NODE_RPATH}"
    BUILD_WITH_INSTALL_RPATH TRUE)
if(NOT TABLE_ASAN_BUILD)
    get_filename_component(TABLE_ABI_FILENAME "${TABLE_ABI_LIBRARY}" NAME)
    add_custom_command(TARGET table_node POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${TABLE_ABI_LIBRARY}"
            "${TABLE_NODE_OUTPUT_DIR}/${TABLE_ABI_FILENAME}"
        VERBATIM)
endif()
