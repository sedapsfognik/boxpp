# =============================================================================
# Ledger Service — a double-entry ledger as a boxpp service
# =============================================================================
# Standalone (boxpp's targets are per protocol, so it is not built in the same
# tree as examples/demo_service):
#   cmake -S examples/ledger_service -B build -DCMAKE_TOOLCHAIN_FILE=<conan_toolchain.cmake>
#
#   ledger/            the ledger library: engine, operations, reconciliation, PostgreSQL storage
#   protocol/          the spec → generated models, service skeleton, clients
#   src/               the service: one handler per endpoint; src/glue/ wires the engine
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

# The framework (boxpp, from this repository), then the protocol, then the ledger.
if(NOT TARGET boxpp::service)
    set(BOXPP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../.. ${CMAKE_BINARY_DIR}/boxpp)
endif()
add_subdirectory(protocol)
add_subdirectory(ledger)

find_package(protobuf CONFIG REQUIRED)

# =============================================================================
# The service
# =============================================================================
# The handlers (src/*.cpp) and the glue between them and the engine (src/glue/*.cpp)
file(GLOB_RECURSE LEDGER_SERVICE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
add_library(ledger_service_endpoints OBJECT ${LEDGER_SERVICE_SOURCES})
target_include_directories(ledger_service_endpoints PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ledger_service_endpoints PUBLIC
    LedgerService_generated_code
    boxpp::service
    ledger_postgres
)
# The runtime's headers, parsed once instead of once per handler
boxpp_precompile_service_headers(ledger_service_endpoints)

add_executable(ledger_service main.cpp)
target_link_libraries(ledger_service PRIVATE
    ledger_service_endpoints
    boxpp::service
    LedgerService_generated_code
    ledger_postgres
    protobuf::libprotobuf
)
