# =============================================================================
# boxpp core — models, validators, readers/writers, HTTP client transport
# =============================================================================
# Built from the repository root (add_subdirectory(core)). The generators live
# in ../tools (tools/boxpp).
# =============================================================================

cmake_minimum_required(VERSION 3.16)
project(boxpp_core VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)

get_filename_component(BOXPP_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
if(NOT DEFINED BOXPP_TOOLS_DIR)
    set(BOXPP_TOOLS_DIR "${BOXPP_ROOT_DIR}/tools")
endif()
# Every generator runs as `${BOXPP_CLI} <command> …` (tools/boxpp); a codegen
# command depends on it and on the whole package it runs.
file(GLOB_RECURSE BOXPP_CODEGEN_PACKAGE CONFIGURE_DEPENDS "${BOXPP_TOOLS_DIR}/boxpp_codegen/*.py")
set(BOXPP_CLI python3 "${BOXPP_TOOLS_DIR}/boxpp")
set(BOXPP_CODEGEN_DEPENDS "${BOXPP_TOOLS_DIR}/boxpp" ${BOXPP_CODEGEN_PACKAGE})
if(NOT COMMAND boxpp_precompile_headers)
    include("${BOXPP_ROOT_DIR}/cmake/BoxppPrecompiledHeaders.cmake")
endif()

# =============================================================================
# Options
# =============================================================================
option(BOXPP_USE_RAPIDJSON_ADAPTER "Use RapidJSON instead of nlohmann::json" OFF)
option(BOXPP_BUILD_TESTS "Build boxpp core tests" ON)
option(BOXPP_BUILD_CURL_TRANSPORT "Build CurlTransport and ServiceProcess (requires libcurl)" ON)

# =============================================================================
# Dependencies
# =============================================================================
find_package(protobuf CONFIG REQUIRED)
find_package(Pistache REQUIRED)

if(BOXPP_BUILD_CURL_TRANSPORT)
    find_package(CURL QUIET)
    if(NOT CURL_FOUND)
        message(STATUS "[boxpp] CURL not found — CurlTransport/ServiceProcess will not be built")
        set(BOXPP_BUILD_CURL_TRANSPORT OFF)
    endif()
endif()

if(BOXPP_USE_RAPIDJSON_ADAPTER)
    message(STATUS "[boxpp] Using RapidJSON for JSON adapter")
    find_package(RapidJSON REQUIRED)
else()
    message(STATUS "[boxpp] Using nlohmann::json for JSON adapter")
    find_package(nlohmann_json REQUIRED)
endif()

# Force Conan protoc to prevent using system protoc
if(DEFINED protobuf_PACKAGE_FOLDER_RELEASE)
    set(Protobuf_PROTOC_EXECUTABLE "${protobuf_PACKAGE_FOLDER_RELEASE}/bin/protoc" 
        CACHE FILEPATH "Conan protoc" FORCE)
    message(STATUS "[boxpp] Using Conan protoc: ${Protobuf_PROTOC_EXECUTABLE}")
endif()

# redis-plus-plus (Conan) for the redis/redis_plus_plus adapters. Its target is
# redis++::redis++_static for a static build, redis++::redis++ for a shared one.
find_package(redis++ CONFIG REQUIRED)
# Boost.Regex (header-only) for pattern validation: libstdc++'s std::regex
# overflows the stack on long input.
find_package(Boost REQUIRED)
if(TARGET redis++::redis++_static)
    set(BOXPP_REDIS_TARGET redis++::redis++_static CACHE INTERNAL "redis-plus-plus target")
else()
    set(BOXPP_REDIS_TARGET redis++::redis++ CACHE INTERNAL "redis-plus-plus target")
endif()

# =============================================================================
# Library Sources
# =============================================================================
# Every .cpp under src/boxpp, but only the JSON adapter the build uses and the CURL
# transport only when CURL was found.
file(GLOB_RECURSE BOXPP_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/boxpp/*.cpp")
if(BOXPP_USE_RAPIDJSON_ADAPTER)
    list(FILTER BOXPP_SOURCES EXCLUDE REGEX ".*/adapters/json/Nlohmann[^/]*\\.cpp$")
else()
    list(FILTER BOXPP_SOURCES EXCLUDE REGEX ".*/adapters/json/RapidJson[^/]*\\.cpp$")
endif()
if(NOT BOXPP_BUILD_CURL_TRANSPORT)
    list(FILTER BOXPP_SOURCES EXCLUDE REGEX ".*/client/(CurlTransport|ServiceProcess)\\.cpp$")
endif()

# =============================================================================
# Library Target
# =============================================================================
add_library(boxpp_core ${BOXPP_SOURCES})
add_library(boxpp::core ALIAS boxpp_core)

# boxpp's own strong types (spec/types: uuid, base64) — generated once, into
# namespace boxpp, from their specs: <boxpp/types/Uuid.hpp>, <boxpp/types/Base64.hpp>.
# Their free functions are hand-written in src/boxpp/types/ (UuidGeneration,
# Base64Encoding). Every protocol uses these (projects never generate them again).
file(GLOB BOXPP_CORE_TYPE_SPECS "${BOXPP_ROOT_DIR}/spec/types/*.yaml")
set(BOXPP_CORE_TYPES_ROOT "${CMAKE_CURRENT_BINARY_DIR}/boxpp_types_generated")
set(BOXPP_CORE_TYPES_DIR "${BOXPP_CORE_TYPES_ROOT}/boxpp/types")
# Each type is <Class>.hpp/.cpp and <Class>Hash.hpp/.cpp; the .cpp files are compiled into boxpp_core.
execute_process(
    COMMAND ${BOXPP_CLI} types --boxpp -o "${BOXPP_CORE_TYPES_DIR}" --list
    OUTPUT_VARIABLE BOXPP_CORE_TYPE_FILES
    RESULT_VARIABLE _boxpp_types_rc
    OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT _boxpp_types_rc EQUAL 0)
    message(FATAL_ERROR "[boxpp] listing boxpp's own types failed")
endif()
string(REPLACE "\n" ";" BOXPP_CORE_TYPE_FILES "${BOXPP_CORE_TYPE_FILES}")
set(BOXPP_CORE_TYPE_SOURCES ${BOXPP_CORE_TYPE_FILES})
list(FILTER BOXPP_CORE_TYPE_SOURCES INCLUDE REGEX "\\.cpp$")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${BOXPP_CORE_TYPE_SPECS})
add_custom_command(
    OUTPUT ${BOXPP_CORE_TYPE_FILES}
    COMMAND ${BOXPP_CLI} types --boxpp -o "${BOXPP_CORE_TYPES_DIR}"
    DEPENDS ${BOXPP_CORE_TYPE_SPECS} ${BOXPP_CODEGEN_DEPENDS}
    COMMENT "[boxpp codegen] boxpp's own types (spec/types)")
add_custom_target(boxpp_core_types_codegen DEPENDS ${BOXPP_CORE_TYPE_FILES})
add_dependencies(boxpp_core boxpp_core_types_codegen)
set_source_files_properties(${BOXPP_CORE_TYPE_SOURCES} PROPERTIES GENERATED TRUE)
target_sources(boxpp_core PRIVATE ${BOXPP_CORE_TYPE_SOURCES})
target_include_directories(boxpp_core PUBLIC $<BUILD_INTERFACE:${BOXPP_CORE_TYPES_ROOT}>)

target_compile_features(boxpp_core PUBLIC cxx_std_17)
boxpp_precompile_headers(boxpp_core ${BOXPP_PCH_STD})

target_include_directories(boxpp_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(boxpp_core
    PUBLIC
        protobuf::libprotobuf
        Pistache::Pistache
)

if(BOXPP_USE_RAPIDJSON_ADAPTER)
    target_compile_definitions(boxpp_core PUBLIC BOXPP_USE_RAPIDJSON_ADAPTER)
    target_link_libraries(boxpp_core PUBLIC rapidjson)
else()
    target_compile_definitions(boxpp_core PUBLIC BOXPP_USE_NLOHMANNJSON_ADAPTER)
    target_link_libraries(boxpp_core PUBLIC nlohmann_json::nlohmann_json)
endif()

if(BOXPP_BUILD_CURL_TRANSPORT)
    target_link_libraries(boxpp_core PUBLIC CURL::libcurl)
    target_compile_definitions(boxpp_core PUBLIC BOXPP_HAS_CURL_TRANSPORT)
    message(STATUS "[boxpp] Building CurlTransport and ServiceProcess")
endif()

target_link_libraries(boxpp_core PUBLIC ${BOXPP_REDIS_TARGET} Boost::headers)

# =============================================================================
# Tests
# =============================================================================
if(BOXPP_BUILD_TESTS)
    enable_testing()
    include(GoogleTest)
    find_package(GTest CONFIG REQUIRED)

    set(BOXPP_TESTS_ENUM_SPEC_DIR       "${CMAKE_CURRENT_SOURCE_DIR}/tests/spec/enums")
    set(BOXPP_TESTS_ENUM_GENERATED_DIR  "${CMAKE_CURRENT_SOURCE_DIR}/tests/generated/enums")
    set(BOXPP_TESTS_MODELS_SPEC_DIR     "${CMAKE_CURRENT_SOURCE_DIR}/tests/spec/models")
    set(BOXPP_TESTS_MODELS_GENERATED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tests/generated/models")
    set(BOXPP_TESTS_PROTO_GENERATED_DIR "${BOXPP_TESTS_MODELS_GENERATED_DIR}")
    set(BOXPP_TESTS_TYPES_SPEC_DIR      "${CMAKE_CURRENT_SOURCE_DIR}/tests/spec/types")
    set(BOXPP_TESTS_TYPES_GENERATED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tests/generated/types")

    # Derived types: the test fixtures (tests/spec/types) and boxpp's own types
    # (spec/types). Models are regenerated when any of them, or the registry, changes.
    file(GLOB BOXPP_TESTS_TYPE_SPECS "${BOXPP_TESTS_TYPES_SPEC_DIR}/*.yaml")
    file(GLOB BOXPP_OWN_TYPE_SPECS "${BOXPP_ROOT_DIR}/spec/types/*.yaml")
    set(BOXPP_TYPE_DEPENDS
        ${BOXPP_CODEGEN_PACKAGE}
        ${BOXPP_TESTS_TYPE_SPECS}
        ${BOXPP_OWN_TYPE_SPECS})

    # ---------------------------------------------------------------------------
    # Per-model output lists (validators, models, protobuf) — computed once.
    # ---------------------------------------------------------------------------
    file(GLOB BOXPP_TESTS_MODEL_YAMLS "${BOXPP_TESTS_MODELS_SPEC_DIR}/*.yaml")
    set(BOXPP_TESTS_MODEL_GENERATED_FILES "")
    set(BOXPP_TESTS_PROTO_GENERATED_FILES "")
    set(BOXPP_TESTS_GENERATED_VALIDATOR_SOURCES "")
    set(BOXPP_TESTS_GENERATED_PROTO_SOURCES "")
    set(BOXPP_TESTS_PROTO_FILES "")
    foreach(YAML_FILE ${BOXPP_TESTS_MODEL_YAMLS})
        get_filename_component(MODEL_NAME ${YAML_FILE} NAME_WE)
        # A model's five files (tools/boxpp_codegen/emit/models.py)
        list(APPEND BOXPP_TESTS_MODEL_GENERATED_FILES
            ${BOXPP_TESTS_MODELS_GENERATED_DIR}/${MODEL_NAME}.hpp
            ${BOXPP_TESTS_MODELS_GENERATED_DIR}/${MODEL_NAME}.cpp
            ${BOXPP_TESTS_MODELS_GENERATED_DIR}/${MODEL_NAME}Validator.hpp
            ${BOXPP_TESTS_MODELS_GENERATED_DIR}/${MODEL_NAME}Validator.tpp
            ${BOXPP_TESTS_MODELS_GENERATED_DIR}/${MODEL_NAME}Validator.cpp)
        list(APPEND BOXPP_TESTS_PROTO_GENERATED_FILES
            ${BOXPP_TESTS_PROTO_GENERATED_DIR}/${MODEL_NAME}.proto
            ${BOXPP_TESTS_PROTO_GENERATED_DIR}/${MODEL_NAME}.pb.cc
            ${BOXPP_TESTS_PROTO_GENERATED_DIR}/${MODEL_NAME}.pb.h)
        list(APPEND BOXPP_TESTS_GENERATED_VALIDATOR_SOURCES
            ${BOXPP_TESTS_MODELS_GENERATED_DIR}/${MODEL_NAME}.cpp
            ${BOXPP_TESTS_MODELS_GENERATED_DIR}/${MODEL_NAME}Validator.cpp)
        list(APPEND BOXPP_TESTS_GENERATED_PROTO_SOURCES
            ${BOXPP_TESTS_PROTO_GENERATED_DIR}/${MODEL_NAME}.pb.cc)
        list(APPEND BOXPP_TESTS_PROTO_FILES ${BOXPP_TESTS_PROTO_GENERATED_DIR}/${MODEL_NAME}.proto)
    endforeach()

    # ---------------------------------------------------------------------------
    # Enum codegen (one command per spec).
    # ---------------------------------------------------------------------------
    # Its files (the enum, its conversions, its groups) come from `boxpp enums --list`, read at
    # configure time: a changed spec configures again.
    file(GLOB BOXPP_TESTS_ENUM_SPECS "${BOXPP_TESTS_ENUM_SPEC_DIR}/*.yaml")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${BOXPP_TESTS_ENUM_SPECS})
    set(BOXPP_TESTS_ENUM_GENERATED_FILES "")
    foreach(ENUM_SPEC ${BOXPP_TESTS_ENUM_SPECS})
        get_filename_component(ENUM_NAME "${ENUM_SPEC}" NAME_WE)
        execute_process(
            COMMAND ${BOXPP_CLI} enums ${ENUM_SPEC} -o ${BOXPP_TESTS_ENUM_GENERATED_DIR} --list
            OUTPUT_VARIABLE _enum_files
            RESULT_VARIABLE _enum_rc
            OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(NOT _enum_rc EQUAL 0)
            message(FATAL_ERROR "[boxpp] listing the files of ${ENUM_SPEC} failed")
        endif()
        string(REPLACE "\n" ";" _enum_files "${_enum_files}")
        list(APPEND BOXPP_TESTS_ENUM_GENERATED_FILES ${_enum_files})
        add_custom_command(
            OUTPUT ${_enum_files}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${BOXPP_TESTS_ENUM_GENERATED_DIR}
            COMMAND ${BOXPP_CLI} enums ${ENUM_SPEC} -o ${BOXPP_TESTS_ENUM_GENERATED_DIR}
            DEPENDS ${BOXPP_CODEGEN_DEPENDS} ${ENUM_SPEC}
            COMMENT "[boxpp] Generating test enum: ${ENUM_NAME}")
    endforeach()
    add_custom_target(boxpp_core_tests_enum_codegen ALL DEPENDS ${BOXPP_TESTS_ENUM_GENERATED_FILES})
    set(BOXPP_TESTS_GENERATED_ENUM_SOURCES ${BOXPP_TESTS_ENUM_GENERATED_FILES})
    list(FILTER BOXPP_TESTS_GENERATED_ENUM_SOURCES INCLUDE REGEX "\\.cpp$")

    # ---------------------------------------------------------------------------
    # Strong types codegen (one stamp for the whole folder).
    # ---------------------------------------------------------------------------
    execute_process(
        COMMAND ${BOXPP_CLI} types ${BOXPP_TESTS_TYPES_SPEC_DIR} -o ${BOXPP_TESTS_TYPES_GENERATED_DIR} --list
        OUTPUT_VARIABLE BOXPP_TESTS_TYPE_FILES
        RESULT_VARIABLE _types_rc
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT _types_rc EQUAL 0)
        message(FATAL_ERROR "[boxpp] listing the test strong types failed")
    endif()
    string(REPLACE "\n" ";" BOXPP_TESTS_TYPE_FILES "${BOXPP_TESTS_TYPE_FILES}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${BOXPP_TESTS_TYPE_SPECS})
    set(BOXPP_TESTS_GENERATED_TYPE_SOURCES ${BOXPP_TESTS_TYPE_FILES})
    list(FILTER BOXPP_TESTS_GENERATED_TYPE_SOURCES INCLUDE REGEX "\\.cpp$")
    add_custom_command(
        OUTPUT ${BOXPP_TESTS_TYPES_GENERATED_DIR}/.stamp ${BOXPP_TESTS_TYPE_FILES}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${BOXPP_TESTS_TYPES_GENERATED_DIR}
        COMMAND ${BOXPP_CLI} types ${BOXPP_TESTS_TYPES_SPEC_DIR} -o ${BOXPP_TESTS_TYPES_GENERATED_DIR}
                --stamp ${BOXPP_TESTS_TYPES_GENERATED_DIR}/.stamp
        DEPENDS ${BOXPP_CODEGEN_DEPENDS} ${BOXPP_TYPE_DEPENDS}
        COMMENT "[boxpp] Generating test strong types")
    add_custom_target(boxpp_core_tests_types_codegen ALL DEPENDS ${BOXPP_TESTS_TYPES_GENERATED_DIR}/.stamp)

    # ---------------------------------------------------------------------------
    # Model validator codegen (one command for every fixture).
    # ---------------------------------------------------------------------------
    add_custom_command(
        OUTPUT ${BOXPP_TESTS_MODEL_GENERATED_FILES}
        COMMAND ${BOXPP_CLI} models ${BOXPP_TESTS_MODEL_YAMLS} -o ${BOXPP_TESTS_MODELS_GENERATED_DIR}
        DEPENDS ${BOXPP_CODEGEN_DEPENDS}
                ${BOXPP_TESTS_MODEL_YAMLS}
                ${BOXPP_TESTS_ENUM_SPECS}
                ${BOXPP_TYPE_DEPENDS}
        COMMENT "[boxpp] Generating test model validators")
    add_custom_target(boxpp_core_tests_models_codegen ALL DEPENDS ${BOXPP_TESTS_MODEL_GENERATED_FILES})

    # ---------------------------------------------------------------------------
    # Protobuf codegen: every fixture's .proto, then protoc on all of them.
    # ---------------------------------------------------------------------------
    add_custom_command(
        OUTPUT ${BOXPP_TESTS_PROTO_GENERATED_FILES}
        COMMAND ${BOXPP_CLI} proto ${BOXPP_TESTS_MODEL_YAMLS} -o ${BOXPP_TESTS_PROTO_GENERATED_DIR}
                --package boxpp.testproto --syntax proto2
        COMMAND ${Protobuf_PROTOC_EXECUTABLE} --cpp_out=${BOXPP_TESTS_PROTO_GENERATED_DIR}
                -I${BOXPP_TESTS_PROTO_GENERATED_DIR} ${BOXPP_TESTS_PROTO_FILES}
        DEPENDS ${BOXPP_CODEGEN_DEPENDS}
                ${BOXPP_TYPE_DEPENDS}
                ${BOXPP_TESTS_MODEL_YAMLS}
        COMMENT "[boxpp] Generating test protobuf files")
    add_custom_target(boxpp_core_tests_proto_gen ALL DEPENDS ${BOXPP_TESTS_PROTO_GENERATED_FILES})

    # ---------------------------------------------------------------------------
    # Test Executable
    # ---------------------------------------------------------------------------
    # Discover test source files
    file(GLOB_RECURSE BOXPP_TEST_SOURCES "tests/*.cpp")
    # Exclude generated files from glob (they're added explicitly)
    list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/generated/.*")
    
    # Database integration tests (tests/adapters/sql/{mysql,postgres}/*IntegrationTest.cpp) run
    # the SQL adapters against a real server through the sqlpp11 connectors.
    # They are built when the connector's client library is available and skip
    # at runtime unless the server is configured through environment variables
    # (BOXPP_TEST_MYSQL_* / BOXPP_TEST_POSTGRES_*, see the test files).
    find_package(Sqlpp11 CONFIG QUIET)
    find_package(libmysqlclient QUIET)
    find_package(PostgreSQL QUIET)
    set(BOXPP_TESTS_MYSQL_INTEGRATION OFF)
    set(BOXPP_TESTS_POSTGRES_INTEGRATION OFF)
    if(Sqlpp11_FOUND AND libmysqlclient_FOUND)
        set(BOXPP_TESTS_MYSQL_INTEGRATION ON)
    endif()
    if(Sqlpp11_FOUND AND PostgreSQL_FOUND)
        set(BOXPP_TESTS_POSTGRES_INTEGRATION ON)
    endif()
    message(STATUS "[boxpp] MySQL integration tests: ${BOXPP_TESTS_MYSQL_INTEGRATION}")
    message(STATUS "[boxpp] PostgreSQL integration tests: ${BOXPP_TESTS_POSTGRES_INTEGRATION}")
    if(NOT BOXPP_TESTS_MYSQL_INTEGRATION)
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/adapters/sql/mysql/.*IntegrationTest\\.cpp$")
    endif()
    if(NOT BOXPP_TESTS_POSTGRES_INTEGRATION)
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/adapters/sql/postgres/.*IntegrationTest\\.cpp$")
    endif()

    # The Telegram Bot API models are the service runtime's (service/telegram), the handler guard
    # logs through spdlog, and boxpp::ServiceError is generated with the runtime (service/spec): their
    # tests are built with the runtime.
    if(NOT BOXPP_BUILD_SERVICE)
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/service/TelegramModelsTest\\.cpp$")
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/service/HandlerGuardTest\\.cpp$")
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/service/ServiceErrorsTest\\.cpp$")
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/service/ResultMacrosTest\\.cpp$")
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/service/RmqResultTest\\.cpp$")
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/service/outbox/.*")
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/service/storage/.*")
    endif()
    # What each database's failures become (tests/service/storage/{mysql,postgres}/), against the server.
    if(NOT BOXPP_TESTS_MYSQL_INTEGRATION)
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/service/storage/mysql/.*")
    endif()
    if(NOT BOXPP_TESTS_POSTGRES_INTEGRATION)
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/service/storage/postgres/.*")
    endif()

    # CurlTransport's test (tests/client/) needs libcurl and a POSIX socket API.
    if(NOT BOXPP_BUILD_CURL_TRANSPORT OR WIN32)
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/tests/client/CurlTransportTest\\.cpp$")
    endif()

    # Exclude JSON adapter-specific tests based on configuration
    if(BOXPP_USE_RAPIDJSON_ADAPTER)
        # Using RapidJSON - exclude nlohmann adapter tests and nlohmann model tests
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/adapters/json/nlohmann/.*")
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/model/nlohmann/.*")
        # Tests still need nlohmann_json for test data setup
        find_package(nlohmann_json REQUIRED)
    else()
        # Using nlohmann - exclude rapidjson adapter tests, rapidjson model tests and their support
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/adapters/json/rapidjson/.*")
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/model/rapidjson/.*")
        list(FILTER BOXPP_TEST_SOURCES EXCLUDE REGEX ".*/support/rapidjson/.*")
    endif()

    # When building with RapidJSON, tests still need nlohmann adapter sources
    # because many tests use NlohmannJsonReader directly for test data setup
    if(BOXPP_USE_RAPIDJSON_ADAPTER)
        set(BOXPP_TESTS_EXTRA_SOURCES
            ${CMAKE_CURRENT_SOURCE_DIR}/src/boxpp/adapters/json/NlohmannJsonReader.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/boxpp/adapters/json/NlohmannJsonWriter.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/boxpp/adapters/json/NlohmannJsonWriterRegistration.cpp
        )
    else()
        set(BOXPP_TESTS_EXTRA_SOURCES "")
    endif()

    # The service runtime's dependency-free parts, unit-tested here too (core/tests/service/):
    # ResourceNames (the spec ↔ settings resource-name check; NamedResources is a template),
    # LogPreview (bodies in logs), WsEnvelope (the WebSocket message envelope), TgTextParsing and
    # TgReplies (how a Telegram bot reads a message and what it answers), RmqDispatch (how a
    # RabbitMQ queue picks a handler). Their sources are compiled into the tests; the tests include
    # only those headers, never one that needs Pistache/AMQP/sqlpp.
    set(BOXPP_SERVICE_SRC_DIR ${BOXPP_ROOT_DIR}/service/src/boxpp/service)
    set(BOXPP_TESTS_SERVICE_SOURCES
        ${BOXPP_SERVICE_SRC_DIR}/ResourceNames.cpp
        ${BOXPP_SERVICE_SRC_DIR}/LogPreview.cpp
        ${BOXPP_SERVICE_SRC_DIR}/ws/WsEnvelope.cpp
        ${BOXPP_SERVICE_SRC_DIR}/telegram/TgTextParsing.cpp
        ${BOXPP_SERVICE_SRC_DIR}/telegram/TgReplies.cpp
        ${BOXPP_SERVICE_SRC_DIR}/rmq/RmqDispatch.cpp
    )

    set_source_files_properties(
        ${BOXPP_TESTS_GENERATED_VALIDATOR_SOURCES}
        ${BOXPP_TESTS_GENERATED_ENUM_SOURCES}
        ${BOXPP_TESTS_GENERATED_TYPE_SOURCES}
        PROPERTIES GENERATED TRUE)
    add_executable(boxpp_core_tests
        ${BOXPP_TEST_SOURCES}
        ${BOXPP_TESTS_GENERATED_VALIDATOR_SOURCES}
        ${BOXPP_TESTS_GENERATED_ENUM_SOURCES}
        ${BOXPP_TESTS_GENERATED_TYPE_SOURCES}
        ${BOXPP_TESTS_GENERATED_PROTO_SOURCES}
        ${BOXPP_TESTS_EXTRA_SOURCES}
        ${BOXPP_TESTS_SERVICE_SOURCES}
    )

    add_dependencies(boxpp_core_tests 
        boxpp_core_tests_types_codegen
        boxpp_core_tests_enum_codegen
        boxpp_core_tests_models_codegen
        boxpp_core_tests_proto_gen
    )

    target_include_directories(boxpp_core_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/generated
    )
    # The service runtime's dependency-free headers (BOXPP_TESTS_SERVICE_SOURCES above).
    target_include_directories(boxpp_core_tests PRIVATE ${BOXPP_ROOT_DIR}/service/src)

    # Link boxpp core library - use force_load on Apple to include static registration objects
    # This is needed because linkers strip unreferenced symbols from static libs
    if(APPLE)
        target_link_options(boxpp_core_tests PRIVATE
            "SHELL:-Wl,-force_load $<TARGET_FILE:boxpp_core>"
        )
        # Still need to link for transitive dependencies
        target_link_libraries(boxpp_core_tests PRIVATE boxpp::core)
    else()
        target_link_libraries(boxpp_core_tests PRIVATE
            -Wl,--whole-archive
            boxpp::core
            -Wl,--no-whole-archive
        )
    endif()

    target_link_libraries(boxpp_core_tests PRIVATE
        GTest::gtest_main
        GTest::gmock
        nlohmann_json::nlohmann_json
    )
    # The generated fixtures' validators are compiled 8 to a translation unit (see
    # service_protocol_validators in cmake/BoxppCodegen.cmake); the tests and
    # protoc's output one by one.
    set_target_properties(boxpp_core_tests PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 8)
    set_source_files_properties(
        ${BOXPP_TEST_SOURCES}
        ${BOXPP_TESTS_GENERATED_PROTO_SOURCES}
        ${BOXPP_TESTS_EXTRA_SOURCES}
        ${BOXPP_TESTS_SERVICE_SOURCES}
        PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
    boxpp_precompile_headers(boxpp_core_tests
        ${BOXPP_PCH_MODELS}
        <gmock/gmock.h>
        <gtest/gtest.h>
        <nlohmann/json.hpp>
    )

    if(BOXPP_BUILD_SERVICE)
        # HandlerGuard.hpp (the handler boundary) logs through spdlog.
        find_package(spdlog REQUIRED)
        target_link_libraries(boxpp_core_tests PRIVATE boxpp_service_telegram spdlog::spdlog)
        # boxpp::ServiceError (boxpp_service_models), its builders and boxpp::ServiceResult (ServiceErrorsTest.cpp), the
        # result macros (ResultMacrosTest.cpp), which failures a RabbitMQ consumer retries (RmqResultTest.cpp), and
        # boxpp::StorageResult, which a ServiceResult is made from (StorageResultTest.cpp);
        # how at-least-once calls are delivered, over an in-memory boxpp_outbox (outbox/OutboxDeliveryTest.cpp,
        # OutboxSettings from boxpp_service_settings).
        set(BOXPP_TESTS_SERVICE_MODEL_SOURCES
            ${BOXPP_SERVICE_SRC_DIR}/ServiceErrors.cpp
            ${BOXPP_SERVICE_SRC_DIR}/ServiceResult.cpp
            ${BOXPP_SERVICE_SRC_DIR}/Failure.cpp
            ${BOXPP_SERVICE_SRC_DIR}/detail/ResultMacroParts.cpp
            ${BOXPP_SERVICE_SRC_DIR}/rmq/RmqAck.cpp
            ${BOXPP_SERVICE_SRC_DIR}/storage/StorageErrors.cpp
            ${BOXPP_SERVICE_SRC_DIR}/storage/StorageResult.cpp
            ${BOXPP_SERVICE_SRC_DIR}/outbox/Deliveries.cpp
            ${BOXPP_SERVICE_SRC_DIR}/outbox/OutboxDelivery.cpp
            ${BOXPP_SERVICE_SRC_DIR}/storage/redis/RedisErrors.cpp)
        # What each database's failures become (tests/service/storage/): their classifiers.
        if(BOXPP_TESTS_MYSQL_INTEGRATION)
            list(APPEND BOXPP_TESTS_SERVICE_MODEL_SOURCES ${BOXPP_SERVICE_SRC_DIR}/storage/mysql/MysqlErrors.cpp)
        endif()
        if(BOXPP_TESTS_POSTGRES_INTEGRATION)
            list(APPEND BOXPP_TESTS_SERVICE_MODEL_SOURCES ${BOXPP_SERVICE_SRC_DIR}/storage/postgres/PostgresErrors.cpp)
        endif()
        target_sources(boxpp_core_tests PRIVATE ${BOXPP_TESTS_SERVICE_MODEL_SOURCES})
        set_source_files_properties(${BOXPP_TESTS_SERVICE_MODEL_SOURCES} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
        target_link_libraries(boxpp_core_tests PRIVATE boxpp_service_models boxpp_service_settings)
    endif()
    if(BOXPP_TESTS_MYSQL_INTEGRATION)
        target_link_libraries(boxpp_core_tests PRIVATE sqlpp11::sqlpp11 libmysqlclient::libmysqlclient)
    endif()
    if(BOXPP_TESTS_POSTGRES_INTEGRATION)
        target_link_libraries(boxpp_core_tests PRIVATE sqlpp11::sqlpp11 PostgreSQL::PostgreSQL)
    endif()

    # Propagate RapidJSON flag to test target (for conditional code in nlohmann adapters)
    if(BOXPP_USE_RAPIDJSON_ADAPTER)
        target_compile_definitions(boxpp_core_tests PRIVATE BOXPP_USE_RAPIDJSON_ADAPTER)
    endif()

    gtest_discover_tests(boxpp_core_tests)
endif()

# =============================================================================
# Code Formatting
# =============================================================================
find_program(CLANG_FORMAT_EXE NAMES clang-format)
if(CLANG_FORMAT_EXE)
    # Build the format list from the same source variables used for compilation —
    # no separate glob to maintain.  Relative paths resolve against WORKING_DIRECTORY.
    set(BOXPP_FORMAT_SOURCES ${BOXPP_SOURCES})

    # Public headers (not enumerated in BOXPP_SOURCES which contains only .cpp files)
    file(GLOB_RECURSE _boxpp_include_headers
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.tpp
    )
    list(APPEND BOXPP_FORMAT_SOURCES ${_boxpp_include_headers})

    # Hand-written test sources — always formatted regardless of BOXPP_BUILD_TESTS
    file(GLOB_RECURSE _boxpp_test_sources
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.hpp
    )
    list(FILTER _boxpp_test_sources EXCLUDE REGEX ".*/generated/.*")
    list(APPEND BOXPP_FORMAT_SOURCES ${_boxpp_test_sources})

    # Generated sources/headers — variables are populated when BOXPP_BUILD_TESTS=ON;
    # appending empty variables is harmless when tests are disabled.
    list(APPEND BOXPP_FORMAT_SOURCES
        ${BOXPP_TESTS_EXTRA_SOURCES}
        ${BOXPP_TESTS_GENERATED_VALIDATOR_SOURCES}
        ${BOXPP_TESTS_ENUM_GENERATED_FILES}
    )
    foreach(_f ${BOXPP_TESTS_MODEL_GENERATED_FILES})
        if(_f MATCHES "\\.hpp$")
            list(APPEND BOXPP_FORMAT_SOURCES ${_f})
        endif()
    endforeach()

    # Safety net: never pass protobuf-generated files to clang-format
    list(FILTER BOXPP_FORMAT_SOURCES EXCLUDE REGEX ".*\\.pb\\.(cc|h)$")

    add_custom_target(boxpp_core_format ALL
        COMMAND ${CLANG_FORMAT_EXE} -i -style=file ${BOXPP_FORMAT_SOURCES}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "[boxpp] Running clang-format"
        VERBATIM
    )

    # Generated files must exist before we can format them; use if(TARGET) so
    # this works regardless of whether BOXPP_BUILD_TESTS is ON or OFF.
    if(TARGET boxpp_core_tests_enum_codegen)
        add_dependencies(boxpp_core_format
            boxpp_core_tests_enum_codegen
            boxpp_core_tests_models_codegen
        )
    endif()
endif()
