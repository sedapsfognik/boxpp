# =============================================================================
# boxpp_precompile_service_headers(<target>)
# =============================================================================
# A service's endpoint files each include the whole runtime: the route macros, Pistache, nlohmann,
# Boost.Regex, protobuf, sqlpp11. Parsed once per file that is about 300k lines, which makes the
# handlers the slowest part of a build. This precompiles <boxpp/service/Precompiled.hpp> once for
# the target, so each handler only parses its own code:
#
#   add_library(my_service_endpoints OBJECT ${MY_ENDPOINT_SOURCES})
#   target_link_libraries(my_service_endpoints PUBLIC MyService_generated_code boxpp::service)
#   boxpp_precompile_service_headers(my_service_endpoints)
#
# BOXPP_PRECOMPILE_HEADERS=OFF turns it off (the code is the same either way).
# =============================================================================

option(BOXPP_PRECOMPILE_HEADERS "Precompile the runtime headers of service endpoint targets" ON)

function(boxpp_precompile_service_headers target)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "boxpp_precompile_service_headers: '${target}' is not a target")
    endif()
    if(BOXPP_PRECOMPILE_HEADERS)
        target_precompile_headers(${target} PRIVATE <boxpp/service/Precompiled.hpp>)
    endif()
endfunction()
