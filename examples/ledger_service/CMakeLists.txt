# =============================================================================
# Ledger Service — a double-entry ledger as a boxpp service
# =============================================================================
# Standalone (boxpp's targets are per protocol, so it is not built in the same
# tree as examples/demo_service):
#   cmake -S examples/ledger_service -B build -DCMAKE_TOOLCHAIN_FILE=<conan_toolchain.cmake>
#
#   src/               the include root (src/README.md): service/ (LedgerService, one <Operation>.cpp each, reconcile/),
#                      triggers/ (one handler per endpoint), storage/ (engine/, PostgreSQL), logic/ (core/,
#                      operations/)
#   tests/             the ledger's tests (ledger_tests), their helpers in tests/support/
#   tools/             ledger_seed_sql: writes the catalog rows into the migration
#   protocol/          the spec → generated models, service skeleton, clients
#   db/ledger/         dbmate migrations → schema.sql → the storage's sqlpp11 tables
#   infra/local/       Terraform: PostgreSQL, RabbitMQ, migrations, the service
# Spec: protocol/spec/service/LedgerService.yaml
# Run:  ./ledger_service config/settings.example.json
# =============================================================================
cmake_minimum_required(VERSION 3.16)

set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
project(ledger_service VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Every warning is an error, as in boxpp itself (see its CMakeLists.txt).
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    add_compile_options(-Wall -Wextra -Werror)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        add_compile_options(-Wno-psabi)
    endif()
endif()

enable_testing()

# The framework (boxpp, from this repository), then the protocol.
if(NOT TARGET boxpp::service)
    set(BOXPP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../.. ${CMAKE_BINARY_DIR}/boxpp)
endif()
add_subdirectory(protocol)

find_package(protobuf CONFIG REQUIRED)
find_package(Sqlpp11 REQUIRED CONFIG)
find_package(PostgreSQL REQUIRED)
find_package(GTest CONFIG REQUIRED)

set(SERVICE_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(LEDGER_DB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/db")

# =============================================================================
# The ledger library: logic/ (core, chart, operations), storage/ (the engine, PostgreSQL), service/reconcile/
# =============================================================================
#   ledger_core      engine, catalog, operations, reconciliation, in-memory storage, storage models (no I/O)
#   ledger_postgres  the PostgreSQL storage (sqlpp11), over the tables generated from db/ledger/schema.sql

# The PostgreSQL storage's sources: the storage, raw SQL, and its parts in storage/detail/.
set(LEDGER_POSTGRES_SOURCES
    ${SERVICE_SRC_DIR}/storage/PostgresStorage.cpp
    ${SERVICE_SRC_DIR}/storage/RawSql.cpp
    ${SERVICE_SRC_DIR}/storage/detail/PostgresQueries.cpp
    ${SERVICE_SRC_DIR}/storage/detail/PostgresTx.cpp)

# The pure code (logic/: the vocabulary, the chart, what the operations build with), the engine and the
# storage, the reconciliation. The operations' journal entries are LedgerService's (src/service/<LedgerOperation>.cpp).
file(GLOB_RECURSE LEDGER_CORE_SOURCES CONFIGURE_DEPENDS
    ${SERVICE_SRC_DIR}/logic/*.cpp
    ${SERVICE_SRC_DIR}/storage/*.cpp
    ${SERVICE_SRC_DIR}/service/reconcile/*.cpp)
list(REMOVE_ITEM LEDGER_CORE_SOURCES ${LEDGER_POSTGRES_SOURCES})
add_library(ledger_core STATIC ${LEDGER_CORE_SOURCES})
target_include_directories(ledger_core PUBLIC ${SERVICE_SRC_DIR})
# The storage hands out the protocol's validated models (protocol/spec/models/storage), so the library
# links the generated validators (and, through them, boxpp core: <boxpp/CheckedAccess.hpp> too), and
# answers in boxpp's storage results (boxpp_storage: StorageResult, StorageError, StorageErrorType).
target_link_libraries(ledger_core PUBLIC service_protocol_validators boxpp_storage)
target_compile_features(ledger_core PUBLIC cxx_std_20)
# The enums are the spec's (protocol/spec/enums/*.yaml): #include "generated/cpp/enums/AccountType.hpp"
target_include_directories(ledger_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/protocol)
add_dependencies(ledger_core service_protocol_enums_codegen)

add_library(ledger_postgres STATIC ${LEDGER_POSTGRES_SOURCES})
target_link_libraries(ledger_postgres PUBLIC ledger_core boxpp_storage_postgres sqlpp11::sqlpp11 PostgreSQL::PostgreSQL)
# sqlpp11 table classes from the committed snapshot of the migrations: #include "db/ledger.h"
boxpp_generate_sql_tables(
    TARGET       ledger_postgres
    SERVICE_SPEC ${CMAKE_CURRENT_SOURCE_DIR}/protocol/spec/service/LedgerService.yaml
    DB_DIR       ${LEDGER_DB_DIR}
)

# =============================================================================
# The service
# =============================================================================
# The service class (src/service/*.cpp): LedgerService, every operation and its pure functions. The tests
# link it too: they call the operations' pure functions (LedgerService::planDepositApproved, …).
file(GLOB LEDGER_SERVICE_CLASS_SOURCES CONFIGURE_DEPENDS ${SERVICE_SRC_DIR}/service/*.cpp)
add_library(ledger_service_class STATIC ${LEDGER_SERVICE_CLASS_SOURCES})
# src/ is the include root: #include "service/LedgerService.hpp", "storage/engine/Ledger.hpp"
target_include_directories(ledger_service_class PUBLIC ${SERVICE_SRC_DIR})
target_link_libraries(ledger_service_class PUBLIC
    LedgerService_generated_code
    boxpp::service
    ledger_postgres
)
# The runtime's headers, parsed once instead of once per file
boxpp_precompile_service_headers(ledger_service_class)

# The handlers (src/triggers/<Endpoint>.cpp), each calling one LedgerService method
file(GLOB LEDGER_TRIGGER_SOURCES CONFIGURE_DEPENDS ${SERVICE_SRC_DIR}/triggers/*.cpp)
add_library(ledger_service_endpoints OBJECT ${LEDGER_TRIGGER_SOURCES})
target_link_libraries(ledger_service_endpoints PUBLIC ledger_service_class)
boxpp_precompile_service_headers(ledger_service_endpoints)

add_executable(ledger_service main.cpp)
target_link_libraries(ledger_service PRIVATE
    ledger_service_endpoints
    boxpp::service
    LedgerService_generated_code
    ledger_postgres
    protobuf::libprotobuf
)

# =============================================================================
# Tools
# =============================================================================
# Writes the catalog rows (the chart, the enum catalogs) into the migration.
add_executable(ledger_seed_sql tools/SeedSql.cpp)
target_link_libraries(ledger_seed_sql PRIVATE ledger_core)

# =============================================================================
# Tests
# =============================================================================
# GTest: unit, operation, property, differential and PostgreSQL tests (tests/<Subject>Test.cpp),
# their helpers in tests/support/.
file(GLOB LEDGER_TEST_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/*.cpp)
add_executable(ledger_tests ${LEDGER_TEST_SOURCES})
target_include_directories(ledger_tests PRIVATE tests)
target_link_libraries(ledger_tests PRIVATE ledger_service_class GTest::gtest)
boxpp_precompile_headers(ledger_tests ${BOXPP_PCH_STD} <gtest/gtest.h>)
target_compile_definitions(ledger_tests PRIVATE
    LEDGER_MIGRATIONS_DIR="${LEDGER_DB_DIR}/ledger/migrations")
add_test(NAME ledger_tests COMMAND ledger_tests)
