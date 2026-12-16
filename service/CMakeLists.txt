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
        COMMAND ${BOXPP_CLI} models ${SETTINGS_SPEC} -o ${BOXPP_SETTINGS_GENERATED_DIR} --strict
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
# boxpp's own models (spec/models/*.yaml, spec/enums/*.yaml → generated/cpp/boxpp/, enums/)
# =============================================================================
# What every service's code shares: boxpp::ServiceError and its boxpp::ServiceErrorType, which
# boxpp::ServiceResult<T> carries and every transport's result answers (Result::of). The models are
# generated in namespace boxpp (`--model-namespace`); code includes them as
# "generated/cpp/boxpp/ServiceError.hpp". A static library on boxpp::core, like the settings.
set(BOXPP_MODELS_SPEC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/spec")
set(BOXPP_MODELS_ROOT "${CMAKE_CURRENT_BINARY_DIR}/models_generated")
set(BOXPP_MODELS_GENERATED_DIR "${BOXPP_MODELS_ROOT}/generated/cpp/boxpp")
set(BOXPP_MODELS_ENUMS_DIR "${BOXPP_MODELS_ROOT}/generated/cpp/enums")

file(GLOB BOXPP_MODEL_SPECS "${BOXPP_MODELS_SPEC_DIR}/models/*.yaml")
file(GLOB BOXPP_MODEL_ENUM_SPECS "${BOXPP_MODELS_SPEC_DIR}/enums/*.yaml")
# A changed spec configures again (the enums' files come from the generator below).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${BOXPP_MODEL_SPECS} ${BOXPP_MODEL_ENUM_SPECS})
set(BOXPP_MODELS_GENERATED_FILES "")
set(BOXPP_MODELS_SOURCES "")
foreach(MODEL_SPEC ${BOXPP_MODEL_SPECS})
    get_filename_component(MODEL_NAME "${MODEL_SPEC}" NAME_WE)
    list(APPEND BOXPP_MODELS_GENERATED_FILES
        ${BOXPP_MODELS_GENERATED_DIR}/${MODEL_NAME}.hpp
        ${BOXPP_MODELS_GENERATED_DIR}/${MODEL_NAME}.cpp
        ${BOXPP_MODELS_GENERATED_DIR}/${MODEL_NAME}Validator.hpp
        ${BOXPP_MODELS_GENERATED_DIR}/${MODEL_NAME}Validator.tpp
        ${BOXPP_MODELS_GENERATED_DIR}/${MODEL_NAME}Validator.cpp)
    list(APPEND BOXPP_MODELS_SOURCES
        ${BOXPP_MODELS_GENERATED_DIR}/${MODEL_NAME}.cpp
        ${BOXPP_MODELS_GENERATED_DIR}/${MODEL_NAME}Validator.cpp)
endforeach()
foreach(ENUM_SPEC ${BOXPP_MODEL_ENUM_SPECS})
    execute_process(
        COMMAND ${BOXPP_CLI} enums ${ENUM_SPEC} -o ${BOXPP_MODELS_ENUMS_DIR} --namespace boxpp --list
        OUTPUT_VARIABLE _ENUM_FILES
        RESULT_VARIABLE _ENUM_LIST_RESULT
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT _ENUM_LIST_RESULT EQUAL 0)
        message(FATAL_ERROR "[boxpp service] listing the files of ${ENUM_SPEC} failed")
    endif()
    string(REPLACE "\n" ";" _ENUM_FILES "${_ENUM_FILES}")
    list(APPEND BOXPP_MODELS_GENERATED_FILES ${_ENUM_FILES})
    foreach(_ENUM_FILE ${_ENUM_FILES})
        if(_ENUM_FILE MATCHES "\\.cpp$")
            list(APPEND BOXPP_MODELS_SOURCES ${_ENUM_FILE})
        endif()
    endforeach()
endforeach()
add_custom_command(
    OUTPUT ${BOXPP_MODELS_GENERATED_FILES}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${BOXPP_MODELS_GENERATED_DIR} ${BOXPP_MODELS_ENUMS_DIR}
    COMMAND ${BOXPP_CLI} enums ${BOXPP_MODEL_ENUM_SPECS} -o ${BOXPP_MODELS_ENUMS_DIR} --namespace boxpp
    COMMAND ${BOXPP_CLI} models ${BOXPP_MODEL_SPECS} -o ${BOXPP_MODELS_GENERATED_DIR} --namespace boxpp --model-namespace boxpp
    DEPENDS ${BOXPP_CODEGEN_DEPENDS} ${BOXPP_MODEL_SPECS} ${BOXPP_MODEL_ENUM_SPECS}
    COMMENT "[boxpp service] Generating boxpp's own models (ServiceError)"
)
set_source_files_properties(${BOXPP_MODELS_SOURCES} PROPERTIES GENERATED TRUE)
add_custom_target(boxpp_service_models_codegen DEPENDS ${BOXPP_MODELS_GENERATED_FILES})

add_library(boxpp_service_models STATIC ${BOXPP_MODELS_SOURCES})
target_include_directories(boxpp_service_models PUBLIC
    ${BOXPP_MODELS_ROOT}
    ${BOXPP_MODELS_ROOT}/generated/cpp
)
target_link_libraries(boxpp_service_models PUBLIC boxpp::core)
add_dependencies(boxpp_service_models boxpp_service_models_codegen)
boxpp_precompile_headers(boxpp_service_models ${BOXPP_PCH_MODELS})
set_target_properties(boxpp_service_models PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 8)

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
boxpp_precompile_headers(boxpp_service_telegram ${BOXPP_PCH_MODELS} <boxpp/model/JsonText.hpp>)
set_target_properties(boxpp_service_telegram PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 8)

# =============================================================================
# Storage results (src/boxpp/service/storage/): what every service's storage answers,
# boxpp::StorageResult<T> with its StorageError. A library of its own on boxpp's models only,
# so a service's storage library (the ledger's core) uses it without the whole runtime.
# =============================================================================
file(GLOB BOXPP_STORAGE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/boxpp/service/storage/*.cpp")
add_library(boxpp_storage STATIC ${BOXPP_STORAGE_SOURCES})
add_library(boxpp::storage ALIAS boxpp_storage)
target_include_directories(boxpp_storage PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(boxpp_storage PUBLIC boxpp_service_models boxpp::core)
target_compile_features(boxpp_storage PUBLIC cxx_std_20)

# The same over PostgreSQL (src/boxpp/service/storage/postgres/): the one catch of sqlpp11
# (guardedPostgres) and what each failure is (postgresError). Its own library, so a storage's pure
# code (the ledger's core) links boxpp_storage without libpq.
file(GLOB BOXPP_STORAGE_POSTGRES_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/boxpp/service/storage/postgres/*.cpp")
add_library(boxpp_storage_postgres STATIC ${BOXPP_STORAGE_POSTGRES_SOURCES})
target_link_libraries(boxpp_storage_postgres PUBLIC boxpp_storage sqlpp11::sqlpp11 PostgreSQL::PostgreSQL)

# The same over MySQL (storage/mysql/: guardedMysql, mysqlError) and Redis (storage/redis/:
# guardedRedis, redisError), each on its own driver.
file(GLOB BOXPP_STORAGE_MYSQL_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/boxpp/service/storage/mysql/*.cpp")
add_library(boxpp_storage_mysql STATIC ${BOXPP_STORAGE_MYSQL_SOURCES})
target_link_libraries(boxpp_storage_mysql PUBLIC boxpp_storage sqlpp11::sqlpp11 libmysqlclient::libmysqlclient)

file(GLOB BOXPP_STORAGE_REDIS_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/boxpp/service/storage/redis/*.cpp")
add_library(boxpp_storage_redis STATIC ${BOXPP_STORAGE_REDIS_SOURCES})
target_link_libraries(boxpp_storage_redis PUBLIC boxpp_storage ${BOXPP_REDIS_TARGET})

# =============================================================================
# Library Target
# =============================================================================
file(GLOB_RECURSE BOXPP_SERVICE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
list(FILTER BOXPP_SERVICE_SOURCES EXCLUDE REGEX ".*/src/boxpp/service/storage/.*")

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
    boxpp_service_models
    boxpp_storage
    boxpp_storage_postgres
    boxpp_storage_mysql
    boxpp_storage_redis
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
