# =============================================================================
# Two protocols in one program (boxpp README: "Several protocols in one build")
# =============================================================================
#   examples/demo_service/protocol    no PROTOCOL: generated as a protocol alone in its build
#   examples/ledger_service/protocol  its spec, generated here with PROTOCOL ledger: everything
#                                     carries its name
# Both define HealthResponse. The check links both protocols' models, validators and C++
# clients into one program, and fails to build or to run if they clash. Standalone:
#   cmake -S examples/multi_protocol -B build-mp -DCMAKE_TOOLCHAIN_FILE=<conan_toolchain.cmake>
#   cmake --build build-mp && build-mp/multi_protocol_check
# =============================================================================
cmake_minimum_required(VERSION 3.22)
cmake_policy(SET CMP0118 NEW)  # the protocols' GENERATED sources, seen from this directory
project(multi_protocol_check LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    add_compile_options(-Wall -Wextra -Werror)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        add_compile_options(-Wno-psabi)
    endif()
endif()
enable_testing()

if(NOT TARGET boxpp::service)
    set(BOXPP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../.. ${CMAKE_BINARY_DIR}/boxpp)
endif()
add_subdirectory(../demo_service/protocol ${CMAKE_BINARY_DIR}/demo_protocol)
# The ledger's spec generated with PROTOCOL ledger here, the way a service that calls the ledger
# does it (the ledger service itself generates it without PROTOCOL, as a protocol alone).
boxpp_generate_protocol(
    NAMESPACE     ledger_api
    PROTOCOL      ledger
    SPEC_DIR      ${CMAKE_CURRENT_SOURCE_DIR}/../ledger_service/protocol/spec
    GENERATED_DIR ${CMAKE_BINARY_DIR}/ledger/generated
)

find_package(protobuf CONFIG REQUIRED)

add_executable(multi_protocol_check main.cpp)
target_link_libraries(multi_protocol_check PRIVATE service_protocol_client ledger_client protobuf::libprotobuf)
add_dependencies(multi_protocol_check service_protocol_codegen ledger_codegen)
add_test(NAME multi_protocol_check COMMAND multi_protocol_check)

# Each service's generated code (router, endpoints, header models) compiles in its layout.
add_custom_target(multi_protocol_services ALL)
add_dependencies(multi_protocol_services DemoService_generated_code LedgerService_generated_code)
