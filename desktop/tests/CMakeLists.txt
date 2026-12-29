find_package(Catch2 3 CONFIG REQUIRED)

add_executable(codelabe_core_tests
    CoreEngineTests.cpp
)

target_link_libraries(codelabe_core_tests PRIVATE
    codelabe_core
    Catch2::Catch2WithMain
)
target_compile_definitions(codelabe_core_tests PRIVATE
    CODELABE_SCHEMA_SQL_PATH="${CMAKE_SOURCE_DIR}/resources/sql/schema_v1.sql"
)
codelabe_apply_warnings(codelabe_core_tests)

include(Catch)
catch_discover_tests(codelabe_core_tests)
