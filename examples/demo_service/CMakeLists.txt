# =============================================================================
# Demo Service — reference service built on boxpp
# =============================================================================
# Built from the boxpp root (BOXPP_BUILD_EXAMPLES, on by default when boxpp is
# the top-level project), or standalone:
#   cmake -S examples/demo_service -B build -DCMAKE_TOOLCHAIN_FILE=<conan_toolchain.cmake>
# The service class: src/service/DemoService.hpp (over the generated DemoServiceBase), its methods in
# src/service/DemoService*.cpp; main.cpp constructs it. Every handler calls one of its methods.
# Showcases one endpoint per transport:
#   HTTP    src/triggers/HttpPublicGetHealth.cpp (server `public`), src/triggers/HttpAdminPostEcho.cpp (server `admin`)
#   WS      src/triggers/WsPublicEcho.cpp, src/triggers/WsPublicGetNote.cpp (server `public`),
#           src/triggers/WsAdminNotesPage.cpp, src/triggers/WsAdminCreateNote.cpp (server `admin`)
#   RMQ     src/triggers/RmqDemoCommandsEchoCommand.cpp, src/triggers/RmqDemoCommandsStoreNote.cpp (queue `demo_commands`),
#           src/triggers/RmqDemoEventsEchoed.cpp, src/triggers/RmqDemoEventsNoteStored.cpp (queue `demo_events`)
#   CHRON   src/triggers/ChronDemoHeartbeat.cpp
#   REDIS   src/triggers/ChronDemoHeartbeat.cpp, src/triggers/RmqDemoEventsNoteStored.cpp
#           → DemoService → src/storage/DemoStorage.cpp (Redis `cache`)
#   TGBOT   src/triggers/TgMainStart.cpp, src/triggers/TgMainSay.cpp, src/triggers/TgMainShowNote.cpp, src/triggers/TgMainText.cpp (bot `main`),
#           src/triggers/TgSupportWelcome.cpp, src/triggers/TgSupportLatestNotes.cpp (bot `support`)
#   SQL     src/triggers/HttpAdminPostNotes.cpp, src/triggers/HttpAdminGetNotes.cpp, src/triggers/HttpAdminGetNotesPublicId.cpp
#           → DemoService → src/storage/DemoStorage.cpp (PostgreSQL `notes` + MySQL `audit`)
#   DB      db/<resource>/migrations (dbmate) → db/<resource>/schema.sql → generated sqlpp11 tables
#   INFRA   infra/local (Terraform: databases, Redis, RabbitMQ, migrations, the service)
# Spec: protocol/spec/service/DemoService.yaml
# Run:  ./demo_service config/settings.example.json
# =============================================================================
cmake_minimum_required(VERSION 3.16)

set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
project(demo_service VERSION 0.1.0 LANGUAGES CXX)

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

# =============================================================================
# Subprojects
# =============================================================================
# The framework first (standalone build only — from the boxpp root it is
# already there), then the protocol, which calls boxpp_generate_protocol().
if(NOT TARGET boxpp::service)
    set(BOXPP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../.. ${CMAKE_BINARY_DIR}/boxpp)
endif()
add_subdirectory(protocol)

# =============================================================================
# Dependencies
# =============================================================================
find_package(protobuf CONFIG REQUIRED)

# =============================================================================
# Generated Code (via protocol/)
# =============================================================================
# DemoService_generated_code is defined by boxpp_generate_protocol() in
# protocol/CMakeLists.txt. It already depends on the codegen step, so linking
# it below guarantees all generated sources exist before this target compiles.

# =============================================================================
# Service Endpoints
# =============================================================================
# The service class (src/service/DemoService*.cpp), the handlers (src/triggers/*.cpp) and the storage
# (src/storage/DemoStorage.cpp)
file(GLOB_RECURSE DEMO_ENDPOINT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_library(demo_service_endpoints OBJECT ${DEMO_ENDPOINT_SOURCES})

# src/ is the include root: #include "service/DemoService.hpp", "storage/DemoStorage.hpp"
target_include_directories(demo_service_endpoints PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(demo_service_endpoints PUBLIC
    DemoService_generated_code
    boxpp::service
)

# The runtime's headers, parsed once instead of once per handler
boxpp_precompile_service_headers(demo_service_endpoints)

# sqlpp11 tables of the service's own databases, generated from the schema
# snapshots of its migrations (db/<resource>/schema.sql): #include "db/notes.h"
boxpp_generate_sql_tables(
    TARGET       demo_service_endpoints
    SERVICE_SPEC ${CMAKE_CURRENT_SOURCE_DIR}/protocol/spec/service/DemoService.yaml
    DB_DIR       ${CMAKE_CURRENT_SOURCE_DIR}/db
)

# =============================================================================
# Main Executable
# =============================================================================
add_executable(demo_service main.cpp)

add_dependencies(demo_service demo_service_endpoints)

target_link_libraries(demo_service PRIVATE
    demo_service_endpoints
    boxpp::service
    DemoService_generated_code
    protobuf::libprotobuf
)

# =============================================================================
# Generated C++ client check
# =============================================================================
# The client boxpp generates from the spec (generated/cpp/client/), compiled and
# driven through a recording transport. Run by the Docker build's tester stage.
add_executable(demo_service_client_test tests/ClientTest.cpp tests/RecordingTransport.cpp tests/CapturingOutboxWriter.cpp)
add_dependencies(demo_service_client_test DemoService_client_codegen)
# The demo's root is the include root: #include "tests/RecordingTransport.hpp"
target_include_directories(demo_service_client_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
# The clients (service_protocol_client) and the models: a client needs no service.
target_link_libraries(demo_service_client_test PRIVATE
    service_protocol_client
    service_protocol_validators
    boxpp::service
    protobuf::libprotobuf
)
