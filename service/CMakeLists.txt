# =============================================================================
# boxpp service runtime — boxpp_service / boxpp::service
# =============================================================================
# Lifecycle, HTTP (Pistache), WebSocket, RabbitMQ, optional Redis, MySQL, PostgreSQL,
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
        ${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp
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

option(BOXPP_WITH_REDIS "Build the boxpp service runtime with Redis support (cpp_redis + tacopie)" ON)

if(BOXPP_WITH_REDIS)
    # Find cpp_redis
    find_path(CPP_REDIS_INCLUDE_DIR
        NAMES cpp_redis/cpp_redis
        HINTS
            $ENV{HOME}/.local/include
            /usr/local/include
            /opt/homebrew/include
    )

    find_library(CPP_REDIS_LIBRARY
        NAMES cpp_redis
        HINTS
            $ENV{HOME}/.local/lib
            /usr/local/lib
            /opt/homebrew/lib
    )
endif()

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
    set(_outputs
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}Validator.hpp
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}Validator.cpp
        ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}.hpp
    )
    list(APPEND BOXPP_SETTINGS_GENERATED_FILES ${_outputs})
    list(APPEND BOXPP_SETTINGS_VALIDATOR_SOURCES ${BOXPP_SETTINGS_GENERATED_DIR}/${SETTINGS_NAME}Validator.cpp)

    add_custom_command(
        OUTPUT ${_outputs}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${BOXPP_SETTINGS_GENERATED_DIR}
        COMMAND python3 ${BOXPP_CODEGEN_TOOLS_DIR}/model_validator_code_generator.py
                ${SETTINGS_SPEC}
                ${BOXPP_SETTINGS_GENERATED_DIR}
                --include-prefix=settings/
        DEPENDS
            ${BOXPP_CODEGEN_TOOLS_DIR}/model_validator_code_generator.py
            ${SETTINGS_SPEC}
        COMMENT "[boxpp service] Generating settings for ${SETTINGS_NAME}"
    )
endforeach()
set_source_files_properties(${BOXPP_SETTINGS_VALIDATOR_SOURCES} PROPERTIES GENERATED TRUE)
add_custom_target(boxpp_service_settings_codegen DEPENDS ${BOXPP_SETTINGS_GENERATED_FILES})

# Standalone OBJECT lib: all settings validators (individual types + aggregate).
# Deliberately has NO dependency on boxpp_service so it can be linked INTO
# boxpp_service without creating a circular dependency.
add_library(boxpp_service_settings OBJECT ${BOXPP_SETTINGS_VALIDATOR_SOURCES})
target_include_directories(boxpp_service_settings PUBLIC
    ${BOXPP_SETTINGS_ROOT}
    ${BOXPP_SETTINGS_ROOT}/generated/cpp
    ${BOXPP_SETTINGS_GENERATED_DIR}
)
target_link_libraries(boxpp_service_settings PUBLIC boxpp::core)
add_dependencies(boxpp_service_settings boxpp_service_settings_codegen)

# =============================================================================
# Library Target
# =============================================================================
file(GLOB BOXPP_SERVICE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

# Exclude RedisClient.cpp when Redis support is disabled (it includes cpp_redis headers)
if(NOT BOXPP_WITH_REDIS)
    list(FILTER BOXPP_SERVICE_SOURCES EXCLUDE REGEX "RedisClient\\.cpp$")
endif()

add_library(boxpp_service OBJECT
    ${BOXPP_SERVICE_SOURCES}
    $<TARGET_OBJECTS:boxpp_service_settings>
)
add_library(boxpp::service ALIAS boxpp_service)

target_compile_definitions(boxpp_service PUBLIC
    $<$<BOOL:${BOXPP_WITH_REDIS}>:BOXPP_WITH_REDIS>
)

target_include_directories(boxpp_service PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
if(BOXPP_WITH_REDIS AND CPP_REDIS_INCLUDE_DIR)
    target_include_directories(boxpp_service PUBLIC ${CPP_REDIS_INCLUDE_DIR})
endif()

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
)
if(BOXPP_WITH_REDIS)
    target_link_libraries(boxpp_service PUBLIC ${CPP_REDIS_LIBRARY})
endif()
