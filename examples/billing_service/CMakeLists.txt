# =============================================================================
# Billing Service — payment providers as a boxpp service
# =============================================================================
# account_service's deposits, withdrawals and payment-provider integrations, moved into their own
# service (docs/DESIGN.md). Standalone, like the ledger (boxpp's targets are per protocol):
#   cmake -S examples/billing_service -B build -DCMAKE_TOOLCHAIN_FILE=<conan_toolchain.cmake>
#
#   protocol/          billing's spec + the ledger's, imported → models, the service, the clients
#   src/               service/ (BillingService, the business logic's entry point), triggers/ (one handler
#                      per endpoint calling it), storage/, psps/ (the providers), logic/ (pure), billing/
#                      (what the service still delegates to)
#   db/billing/        dbmate migrations → schema.sql → the storage's sqlpp11 tables
# Spec: protocol/spec/service/BillingService.yaml
# Run:  ./billing_service config/settings.example.json
# =============================================================================
cmake_minimum_required(VERSION 3.16)

set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
project(billing_service VERSION 0.1.0 LANGUAGES CXX)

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
find_package(OpenSSL REQUIRED)

# =============================================================================
# The business logic: the service class (src/service/, over the generated BillingServiceBase) and what it
# holds (src/billing/, src/logic/, src/psps/, src/storage/)
# =============================================================================
# One library, since billing's code takes the service for what it needs (BillingService&): the tests link
# it too.
file(GLOB_RECURSE BILLING_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/billing/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/logic/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/psps/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/storage/*.cpp")
file(GLOB BILLING_SERVICE_CLASS_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/service/*.cpp")
add_library(billing STATIC ${BILLING_SOURCES} ${BILLING_SERVICE_CLASS_SOURCES})
target_include_directories(billing PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/protocol ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(billing PUBLIC
    BillingService_generated_code
    service_protocol_validators
    billing_clients
    boxpp::service
    sqlpp11::sqlpp11
    PostgreSQL::PostgreSQL
    OpenSSL::Crypto
)
target_compile_features(billing PUBLIC cxx_std_20)
add_dependencies(billing service_protocol_codegen)
# sqlpp11 table classes from the committed snapshot of the migrations: #include "db/billing.h"
boxpp_generate_sql_tables(
    TARGET       billing
    SERVICE_SPEC ${CMAKE_CURRENT_SOURCE_DIR}/protocol/spec/service/BillingService.yaml
    DB_DIR       ${CMAKE_CURRENT_SOURCE_DIR}/db
)

# =============================================================================
# The triggers: one handler per endpoint (src/triggers/Http*.cpp, Chron*.cpp), each calling the service
# =============================================================================
file(GLOB BILLING_HANDLER_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/triggers/*.cpp")
add_library(billing_service_endpoints OBJECT ${BILLING_HANDLER_SOURCES})
target_include_directories(billing_service_endpoints PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(billing_service_endpoints PUBLIC
    boxpp::service
    billing
)
boxpp_precompile_service_headers(billing_service_endpoints)

add_executable(billing_service main.cpp)
target_link_libraries(billing_service PRIVATE
    billing_service_endpoints
    boxpp::service
    billing
    protobuf::libprotobuf
)

# =============================================================================
# Tests
# =============================================================================
find_package(GTest CONFIG REQUIRED)
file(GLOB BILLING_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp)
add_executable(billing_tests ${BILLING_TEST_SOURCES})
target_link_libraries(billing_tests PRIVATE billing GTest::gtest GTest::gtest_main)
add_test(NAME billing_tests COMMAND billing_tests)
