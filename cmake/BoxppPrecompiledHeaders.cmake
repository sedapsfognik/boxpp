# =============================================================================
# Precompiled headers
# =============================================================================
# The headers (nearly) every translation unit of a kind includes, parsed once per
# target instead of once per file: the standard library, and the model and
# validator headers. boxpp's own targets use them through
# boxpp_precompile_headers(); a service's endpoint target opts in with
# boxpp_precompile_service_headers(<target>) (cmake/BoxppService.cmake).
#
# They are a build optimisation only: every file still includes what it uses,
# and BOXPP_PRECOMPILE_HEADERS=OFF builds without any of them (a file that forgot
# an include fails there).
#
# The lists are cache variables, so a project that adds boxpp with
# add_subdirectory() sees them too.
# =============================================================================

option(BOXPP_PRECOMPILE_HEADERS "Precompile the common headers of boxpp's targets and of service endpoint targets" ON)

set(BOXPP_PCH_STD
    <algorithm>
    <chrono>
    <cstdint>
    <functional>
    <map>
    <memory>
    <optional>
    <sstream>
    <stdexcept>
    <string>
    <string_view>
    <type_traits>
    <utility>
    <vector>
    CACHE INTERNAL "boxpp: standard headers to precompile")

set(BOXPP_PCH_MODELS
    ${BOXPP_PCH_STD}
    <boxpp/adapters/adapter_registry.hpp>
    <boxpp/adapters/data_reader.hpp>
    <boxpp/adapters/data_writer.hpp>
    <boxpp/model/model_validator.hpp>
    <boxpp/validators/error_list.hpp>
    <boxpp/validators/field/array_field_validator.hpp>
    <boxpp/validators/field/bool_field_validator.hpp>
    <boxpp/validators/field/double_field_validator.hpp>
    <boxpp/validators/field/integer_enum_field_validator.hpp>
    <boxpp/validators/field/integer_field_validator.hpp>
    <boxpp/validators/field/json_field_validator.hpp>
    <boxpp/validators/field/nested_object_field_validator.hpp>
    <boxpp/validators/field/string_enum_field_validator.hpp>
    <boxpp/validators/field/string_validator.hpp>
    <boxpp/validators/object/object_validator_base.hpp>
    CACHE INTERNAL "boxpp: model and validator headers to precompile")

# boxpp_precompile_headers(<target> <header>...)
#   Precompiles the headers for the target's files, unless BOXPP_PRECOMPILE_HEADERS
#   is OFF.
function(boxpp_precompile_headers TARGET)
    if(BOXPP_PRECOMPILE_HEADERS)
        target_precompile_headers(${TARGET} PRIVATE ${ARGN})
    endif()
endfunction()
