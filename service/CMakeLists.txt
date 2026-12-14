# =============================================================================
# boxpp service runtime — boxpp_service / boxpp::service
# =============================================================================
# Lifecycle, HTTP (Pistache), WebSocket, RabbitMQ, Redis, MySQL, PostgreSQL,
# Telegram bot, scheduler, routing macros and auth, built on boxpp::core.
# The runtime's settings models (settings/*.yaml) are generated here.
# =============================================================================

# =============================================================================
# Code Formatting
# =============================================================================
find_program(CLANG_FORMAT_EXE NAMES clang-format)
if(CLANG_FORMAT_EXE)
    file(GLOB_RECURSE BOXPP_SERVICE_FORMAT_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/*.tpp
    )

    # Exclude generated files
    list(FILTER BOXPP_SERVICE_FORMAT_SOURCES EXCLUDE REGEX ".*/generated/.*")

    add_custom_target(boxpp_service_format ALL
        COMMAND ${CLANG_FORMAT_EXE} -i -style=file ${BOXPP_SERVICE_FORMAT_SOURCES}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "[boxpp service] Running clang-format"
        VERBATIM
    )
endif()

# =============================================================================
# Dependencies
# =============================================================================
find_package(Pistache REQUIRED)
find_package(spdlog REQUIRED)
find_package(nlohmann_json REQUIRED)
find_package(Sqlpp11 REQUIRED CONFIG)
find_package(libmysqlclient REQUIRED)
find_package(PostgreSQL REQUIRED)
find_package(date REQUIRED)
find_package(CURL REQUIRED)
find_package(amqpcpp REQUIRED)
find_package(Libevent REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(protobuf REQUIRED)
find_package(Boost REQUIRED)
find_package(redis++ CONFIG REQUIRED)

# =============================================================================
# Runtime settings (settings/*.yaml → generated/cpp/settings/)
# =============================================================================
# Generated into the build tree. Code includes them as
# "generated/cpp/settings/Settings.hpp" and <settings/BaseSettings.hpp>.
set(BOXPP_SETTINGS_SPEC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/settings")
set(BOXPP_SETTINGS_ROOT "${CMAKE_CURRENT_BINARY_DIR}/settings_generated")
set(BOXPP_SETTINGS_GENERATED_DIR "${BOXPP_SETTINGS_ROOT}/generated/cpp/settings")

file(GLOB BOXPP_SETTINGS_SPECS "${BOXPP_SETTINGS_SPEC_DIR}/*.yaml")
set(BOXPP_SETTINGS_GENERATED_FILES "")
set(BOXPP_SETTINGS_VALIDATOR_SOURCES "")
foreach(SETTINGS_SPEC ${BOXPP_SETTINGS_SPECS})
    get_filename_component(SETTINGS_NAME "${SETTINGS_SPEC}" NAME_WE)
    # A model's five files (tools/boxpp_codegen/emit/models.py): the model and its validator,
    # each declared (.hpp) and defined (.cpp), and the validator's templates (.tpp).
    set(_outputs
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}.hpp
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}.cpp
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}Validator.hpp
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}Validator.tpp
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}Validator.cpp
    )
    list(APPEND BOXPP_SETTINGS_GENERATED_FILES ${_outputs})
    list(APPEND BOXPP_SETTINGS_VALIDATOR_SOURCES
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}.cpp
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}Validator.cpp)

    add_custom_command(
        OUTPUT ${_outputs}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${BOXPP_SETTINGS_GENERATED_DIR}
        COMMAND ${BOXPP_CLI} models ${SETTINGS_SPEC} -o ${BOXPP_SETTINGS_GENERATED_DIR}
        DEPENDS
            ${BOXPP_CODEGEN_DEPENDS}
            ${SETTINGS_SPEC}
        COMMENT "[boxpp service] Generating settings for ${SETTINGS_NAME}"
    )
endforeach()
set_source_files_properties(${BOXPP_SETTINGS_VALIDATOR_SOURCES} PROPERTIES GENERATED TRUE)
add_custom_target(boxpp_service_settings_codegen DEPENDS ${BOXPP_SETTINGS_GENERATED_FILES})

# Static lib: all settings validators (individual types + aggregate), compiled
# once and linked by boxpp_service and by a protocol's service_protocol_validators
# (a binary may link both; a static library is pulled in only once).
# Deliberately has NO dependency on boxpp_service, so there is no cycle.
add_library(boxpp_service_settings STATIC ${BOXPP_SETTINGS_VALIDATOR_SOURCES})
target_include_directories(boxpp_service_settings PUBLIC
    ${BOXPP_SETTINGS_ROOT}
    ${BOXPP_SETTINGS_ROOT}/generated/cpp
    ${BOXPP_SETTINGS_GENERATED_DIR}
)
target_link_libraries(boxpp_service_settings PUBLIC boxpp::core)
add_dependencies(boxpp_service_settings boxpp_service_settings_codegen)
boxpp_precompile_headers(boxpp_service_settings ${BOXPP_PCH_MODELS})
# Compiled 8 to a translation unit, like every library of generated models (see
# service_protocol_validators in cmake/BoxppCodegen.cmake).
set_target_properties(boxpp_service_settings PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 8)

# =============================================================================
# Telegram Bot API models (telegram/*.yaml → generated/cpp/telegram/)
# =============================================================================
# What the Telegram client sends to and reads from the Bot API, as boxpp models:
# it builds and reads them only through their generated validators. A static
# library on boxpp::core (like the settings), so boxpp_core_tests can test them.
set(BOXPP_TELEGRAM_SPEC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/telegram")
set(BOXPP_TELEGRAM_ROOT "${CMAKE_CURRENT_BINARY_DIR}/telegram_generated")
set(BOXPP_TELEGRAM_GENERATED_DIR "${BOXPP_TELEGRAM_ROOT}/generated/cpp/telegram")

file(GLOB BOXPP_TELEGRAM_SPECS "${BOXPP_TELEGRAM_SPEC_DIR}/*.yaml")
set(BOXPP_TELEGRAM_GENERATED_FILES "")
set(BOXPP_TELEGRAM_VALIDATOR_SOURCES "")
foreach(TELEGRAM_SPEC ${BOXPP_TELEGRAM_SPECS})
    get_filename_component(TELEGRAM_NAME "${TELEGRAM_SPEC}" NAME_WE)
    list(APPEND BOXPP_TELEGRAM_GENERATED_FILES
        ${BOXPP_TELEGRAM_GENERATED_DIR}/${TELEGRAM_NAME}.hpp
        ${BOXPP_TELEGRAM_GENERATED_DIR}/${TELEGRAM_NAME}.cpp
        ${BOXPP_TELEGRAM_GENERATED_DIR}/${TELEGRAM_NAME}Validator.hpp
        ${BOXPP_TELEGRAM_GENERATED_DIR}/${TELEGRAM_NAME}Validator.tpp
        ${BOXPP_TELEGRAM_GENERATED_DIR}/${TELEGRAM_NAME}Validator.cpp)
    list(APPEND BOXPP_TELEGRAM_VALIDATOR_SOURCES
        ${BOXPP_TELEGRAM_GENERATED_DIR}/${TELEGRAM_NAME}.cpp
        ${BOXPP_TELEGRAM_GENERATED_DIR}/${TELEGRAM_NAME}Validator.cpp)
endforeach()
add_custom_command(
    OUTPUT ${BOXPP_TELEGRAM_GENERATED_FILES}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${BOXPP_TELEGRAM_GENERATED_DIR}
    COMMAND ${BOXPP_CLI} models ${BOXPP_TELEGRAM_SPECS} -o ${BOXPP_TELEGRAM_GENERATED_DIR}
    DEPENDS ${BOXPP_CODEGEN_DEPENDS} ${BOXPP_TELEGRAM_SPECS}
    COMMENT "[boxpp service] Generating the Telegram Bot API models"
)
set_source_files_properties(${BOXPP_TELEGRAM_VALIDATOR_SOURCES} PROPERTIES GENERATED TRUE)
add_custom_target(boxpp_service_telegram_codegen DEPENDS ${BOXPP_TELEGRAM_GENERATED_FILES})

add_library(boxpp_service_telegram STATIC ${BOXPP_TELEGRAM_VALIDATOR_SOURCES})
target_include_directories(boxpp_service_telegram PUBLIC ${BOXPP_TELEGRAM_ROOT}/generated/cpp)
target_link_libraries(boxpp_service_telegram PUBLIC boxpp::core)
add_dependencies(boxpp_service_telegram boxpp_service_telegram_codegen)
boxpp_precompile_headers(boxpp_service_telegram ${BOXPP_PCH_MODELS} <boxpp/model/NestedJson.hpp>)
set_target_properties(boxpp_service_telegram PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 8)

# =============================================================================
# Library Target
# =============================================================================
file(GLOB_RECURSE BOXPP_SERVICE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_library(boxpp_service OBJECT
    ${BOXPP_SERVICE_SOURCES}
)
add_library(boxpp::service ALIAS boxpp_service)

target_include_directories(boxpp_service PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
boxpp_precompile_headers(boxpp_service
    ${BOXPP_PCH_STD}
    <nlohmann/json.hpp>
    <spdlog/spdlog.h>
)

target_link_libraries(boxpp_service PRIVATE boxpp_service_telegram)
target_link_libraries(boxpp_service PUBLIC
    boxpp_service_settings
    boxpp::core
    Pistache::Pistache
    spdlog::spdlog
    nlohmann_json::nlohmann_json
    sqlpp11::sqlpp11
    libmysqlclient::libmysqlclient
    PostgreSQL::PostgreSQL
    date::date
    CURL::libcurl
    amqpcpp
    libevent::libevent
    OpenSSL::SSL
    OpenSSL::Crypto
    protobuf::libprotobuf
    Boost::headers
    ${BOXPP_REDIS_TARGET}
)
