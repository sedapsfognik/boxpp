# =============================================================================
# ledger — the double-entry ledger library (engine, templates, reconciliation)
# =============================================================================
# Built as part of examples/ledger_service (add_subdirectory(ledger)): its
# PostgreSQL storage uses boxpp's sqlpp11 stack and the tables generated from
# the service's schema snapshot (db/ledger/schema.sql).
#   ledger_core      engine, catalog, templates, reconciliation, in-memory storage, storage models (no I/O)
#   ledger_postgres  the PostgreSQL storage (sqlpp11)
#   ledger_seed_sql  prints the chart's seed migration
#   ledger_tests     GTest: unit, template, property, differential and PostgreSQL tests
# =============================================================================

set(LEDGER_DB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../db")

# --- ledger_core: generic engine, in-memory storage, templates, reconciliation (no I/O deps) ----
# One .cpp per journal template, named like its JournalTemplate, in a folder per module
# (src/templates/<module>/<JournalTemplate>.cpp, plus the module's <Module>Shared.cpp).
file(GLOB LEDGER_TEMPLATE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/templates/*/*.cpp)
add_library(ledger_core STATIC
  ${LEDGER_TEMPLATE_SOURCES}
  src/core/types.cpp
  src/core/catalog.cpp
  src/core/validation.cpp
  src/engine/ledger.cpp
  src/storage/memory_storage.cpp
  src/templates/chart.cpp
  src/templates/accounts.cpp
  src/templates/common.cpp
  src/reconcile/reconciler.cpp
)
target_include_directories(ledger_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
# The storage hands out the protocol's validated models (protocol/spec/models/storage), so the library
# links the generated validators (and, through them, boxpp core: <boxpp/safe.hpp> too).
target_link_libraries(ledger_core PUBLIC service_protocol_validators)
target_compile_features(ledger_core PUBLIC cxx_std_20)
# The enums are the spec's (protocol/spec/enums/*.yaml): #include "generated/cpp/enums/AccountType.hpp"
target_include_directories(ledger_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../protocol)
add_dependencies(ledger_core service_protocol_enums_codegen)

# --- ledger_postgres: the PostgreSQL storage -----------------------------------------------------
find_package(Sqlpp11 REQUIRED CONFIG)
find_package(PostgreSQL REQUIRED)
add_library(ledger_postgres STATIC src/storage/postgres_storage.cpp)
target_link_libraries(ledger_postgres PUBLIC ledger_core sqlpp11::sqlpp11 PostgreSQL::PostgreSQL)
# sqlpp11 table classes from the committed snapshot of the migrations: #include "db/ledger.h"
boxpp_generate_sql_tables(
  TARGET       ledger_postgres
  SERVICE_SPEC ${CMAKE_CURRENT_SOURCE_DIR}/../protocol/spec/service/LedgerService.yaml
  DB_DIR       ${LEDGER_DB_DIR}
)

# --- tools ---------------------------------------------------------------------------------------
add_executable(ledger_seed_sql tools/seed_sql.cpp)
target_link_libraries(ledger_seed_sql PRIVATE ledger_core)

# --- tests ---------------------------------------------------------------------------------------
find_package(GTest CONFIG REQUIRED)
add_executable(ledger_tests
  tests/test_main.cpp
  tests/core_test.cpp
  tests/engine_test.cpp
  tests/payments_test.cpp
  tests/poker_test.cpp
  tests/casino_test.cpp
  tests/compat_test.cpp
  tests/transaction_test.cpp
  tests/other_templates_test.cpp
  tests/reconcile_test.cpp
  tests/property_test.cpp
  tests/postgres_test.cpp
)
target_include_directories(ledger_tests PRIVATE tests)
target_link_libraries(ledger_tests PRIVATE ledger_postgres GTest::gtest)
boxpp_precompile_headers(ledger_tests ${BOXPP_PCH_STD} <gtest/gtest.h>)
target_compile_definitions(ledger_tests PRIVATE
  LEDGER_WITH_POSTGRES=1
  LEDGER_MIGRATIONS_DIR="${LEDGER_DB_DIR}/ledger/migrations")
add_test(NAME ledger_tests COMMAND ledger_tests)
