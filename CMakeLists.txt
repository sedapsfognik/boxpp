# =============================================================================
# boxpp — YAML-spec-driven C++ service framework
# =============================================================================
#   core/      boxpp::core     models, validators, readers/writers, HTTP client
#   service/   boxpp::service  service runtime (HTTP, WebSocket, RabbitMQ, Redis,
#                              MySQL, Telegram bot, scheduler, lifecycle)
#   tools/                     code generators (Python)
#   cmake/BoxppCodegen.cmake   boxpp_generate_protocol(): codegen wiring for a
#                              project's protocol (YAML specs)
#   cmake/BoxppService.cmake   boxpp_precompile_service_headers(): the runtime
#                              headers precompiled for a service's endpoints
#   examples/demo_service/     reference service, one endpoint per transport
#
# Use from a service:
#   add_subdirectory(boxpp)                        # framework first
#   add_subdirectory(protocol)                     # calls boxpp_generate_protocol()
#   target_link_libraries(my_service PRIVATE MyService_generated_code boxpp::service)
#
# Dependencies come from Conan (see conanfile.txt).
# =============================================================================

cmake_minimum_required(VERSION 3.16)
project(boxpp VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(_boxpp_top_level ON)
else()
    set(_boxpp_top_level OFF)
endif()

# The runtime is C++20; consumers usually set this themselves before adding boxpp.
if(NOT DEFINED CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif()

option(BOXPP_BUILD_SERVICE "Build the boxpp service runtime (boxpp::service)" ON)
option(BOXPP_WARNINGS_AS_ERRORS "Build boxpp's code with -Wall -Wextra -Werror" ON)

# Every warning is an error in boxpp's own code, generated code included. Third-party headers come
# in as system includes and stay quiet. -Wno-psabi: GCC's note that an ABI detail of passing a
# struct with a double changed in GCC 10 on some targets (aarch64) is about the compiler, not the code.
if(BOXPP_WARNINGS_AS_ERRORS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    add_compile_options(-Wall -Wextra -Werror)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        add_compile_options(-Wno-psabi)
    endif()
endif()
option(BOXPP_BUILD_EXAMPLES "Build examples/demo_service" ${_boxpp_top_level})
# clang-format rewrites boxpp's sources in place on every build: for boxpp's own build only, not
# for a project that builds boxpp as a subdirectory (its clang-format may be another version).
option(BOXPP_FORMAT "Run clang-format on boxpp's sources as part of the build" ${_boxpp_top_level})

set(BOXPP_TOOLS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tools")
set(BOXPP_CMAKE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(${BOXPP_CMAKE_DIR}/BoxppCodegen.cmake)
include(${BOXPP_CMAKE_DIR}/BoxppPrecompiledHeaders.cmake)
include(${BOXPP_CMAKE_DIR}/BoxppService.cmake)

add_subdirectory(core)

if(BOXPP_BUILD_SERVICE)
    add_subdirectory(service)
endif()

if(BOXPP_BUILD_EXAMPLES AND BOXPP_BUILD_SERVICE)
    add_subdirectory(examples/demo_service)
endif()
