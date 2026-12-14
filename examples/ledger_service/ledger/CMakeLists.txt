# =============================================================================
# ledger — the double-entry ledger library (engine, operations, reconciliation)
# =============================================================================
# Built as part of examples/ledger_service (add_subdirectory(ledger)): its
# PostgreSQL storage uses boxpp's sqlpp11 stack and the tables generated from
# the service's schema snapshot (db/ledger/schema.sql).
#   ledger_core      engine, catalog, operations, reconciliation, in-memory storage, storage models (no I/O)
#   ledger_postgres  the PostgreSQL storage (sqlpp11)
#   ledger_seed_sql  prints the chart's seed migration
#   ledger_tests     GTest: unit, operation, property, differential and PostgreSQL tests
# =============================================================================

set(LEDGER_DB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../db")

# The PostgreSQL storage's sources: the storage, raw SQL, and its parts in storage/detail/.
set(LEDGER_POSTGRES_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/storage/PostgresStorage.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/storage/RawSql.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/storage/detail/PostgresColumns.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/storage/detail/PostgresQueries.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/storage/detail/PostgresRows.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/storage/detail/PostgresTx.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/storage/detail/PostgresWrite.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/storage/detail/SqlParameters.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/storage/detail/SqlppBoundary.cpp)

# --- ledger_core: generic engine, in-memory storage, operations, reconciliation (no I/O deps) ----
# One .cpp per operation, named like its LedgerOperation, in a folder per module
# (src/ledger/operations/<module>/<LedgerOperation>.cpp, beside the module's helpers).
file(GLOB_RECURSE LEDGER_CORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/ledger/*.cpp)
list(REMOVE_ITEM LEDGER_CORE_SOURCES ${LEDGER_POSTGRES_SOURCES})
add_library(ledger_core STATIC ${LEDGER_CORE_SOURCES})
target_include_directories(ledger_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# The storage hands out the protocol's validated models (protocol/spec/models/storage), so the library
# links the generated validators (and, through them, boxpp core: <boxpp/CheckedAccess.hpp> too).
target_link_libraries(ledger_core PUBLIC service_protocol_validators)
target_compile_features(ledger_core PUBLIC cxx_std_20)
# The enums are the spec's (protocol/spec/enums/*.yaml): #include "generated/cpp/enums/AccountType.hpp"
target_include_directories(ledger_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../protocol)
add_dependencies(ledger_core service_protocol_enums_codegen)

# --- ledger_postgres: the PostgreSQL storage -----------------------------------------------------
find_package(Sqlpp11 REQUIRED CONFIG)
find_package(PostgreSQL REQUIRED)
add_library(ledger_postgres STATIC ${LEDGER_POSTGRES_SOURCES})
target_link_libraries(ledger_postgres PUBLIC ledger_core sqlpp11::sqlpp11 PostgreSQL::PostgreSQL)
# sqlpp11 table classes from the committed snapshot of the migrations: #include "db/ledger.h"
boxpp_generate_sql_tables(
  TARGET       ledger_postgres
  SERVICE_SPEC ${CMAKE_CURRENT_SOURCE_DIR}/../protocol/spec/service/LedgerService.yaml
  DB_DIR       ${LEDGER_DB_DIR}
)

# --- tools ---------------------------------------------------------------------------------------
add_executable(ledger_seed_sql tools/SeedSql.cpp)
target_link_libraries(ledger_seed_sql PRIVATE ledger_core)

# --- tests ---------------------------------------------------------------------------------------
find_package(GTest CONFIG REQUIRED)
# The tests (tests/<Subject>Test.cpp) and their helpers (tests/support/).
file(GLOB LEDGER_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/*.cpp)
add_executable(ledger_tests ${LEDGER_TEST_SOURCES})
target_include_directories(ledger_tests PRIVATE tests)
# The HTTP load test (HttpLoadTest.cpp) drives a running service through its generated C++ client.
target_link_libraries(ledger_tests PRIVATE ledger_postgres service_protocol_client GTest::gtest)
boxpp_precompile_headers(ledger_tests ${BOXPP_PCH_STD} <gtest/gtest.h>)
target_compile_definitions(ledger_tests PRIVATE
  LEDGER_MIGRATIONS_DIR="${LEDGER_DB_DIR}/ledger/migrations")
add_test(NAME ledger_tests COMMAND ledger_tests)
