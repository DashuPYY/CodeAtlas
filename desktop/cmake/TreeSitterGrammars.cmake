include(FetchContent)

FetchContent_Declare(
    ts_cpp
    GIT_REPOSITORY https://github.com/tree-sitter/tree-sitter-cpp.git
    GIT_TAG        v0.23.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(ts_cpp)

add_library(tree_sitter_cpp STATIC
    ${ts_cpp_SOURCE_DIR}/src/parser.c
    ${ts_cpp_SOURCE_DIR}/src/scanner.c
)
target_include_directories(tree_sitter_cpp PUBLIC ${ts_cpp_SOURCE_DIR}/src)
if(MSVC)
    target_compile_options(tree_sitter_cpp PRIVATE /W0)
else()
    target_compile_options(tree_sitter_cpp PRIVATE -w)
endif()

FetchContent_Declare(
    ts_cmake
    GIT_REPOSITORY https://github.com/uyha/tree-sitter-cmake.git
    GIT_TAG        v0.6.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(ts_cmake)

add_library(tree_sitter_cmake STATIC
    ${ts_cmake_SOURCE_DIR}/src/parser.c
    ${ts_cmake_SOURCE_DIR}/src/scanner.c
)
target_include_directories(tree_sitter_cmake PUBLIC ${ts_cmake_SOURCE_DIR}/src)
if(MSVC)
    target_compile_options(tree_sitter_cmake PRIVATE /W0)
else()
    target_compile_options(tree_sitter_cmake PRIVATE -w)
endif()
