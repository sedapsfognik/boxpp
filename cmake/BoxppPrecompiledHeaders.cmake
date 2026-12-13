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
    <boxpp/adapters/AdapterRegistry.hpp>
    <boxpp/adapters/IDataReader.hpp>
    <boxpp/adapters/IDataWriter.hpp>
    <boxpp/model/IModelValidator.hpp>
    <boxpp/validators/ErrorList.hpp>
    <boxpp/validators/field/ArrayFieldValidator.hpp>
    <boxpp/validators/field/BoolFieldValidator.hpp>
    <boxpp/validators/field/DoubleFieldValidator.hpp>
    <boxpp/validators/field/IntegerEnumFieldValidator.hpp>
    <boxpp/validators/field/IntegerFieldValidator.hpp>
    <boxpp/validators/field/JsonFieldValidator.hpp>
    <boxpp/validators/field/NestedObjectFieldValidator.hpp>
    <boxpp/validators/field/StringEnumFieldValidator.hpp>
    <boxpp/validators/field/StringFieldValidator.hpp>
    <boxpp/validators/ObjectValidatorBase.hpp>
    CACHE INTERNAL "boxpp: model and validator headers to precompile")

# boxpp_precompile_headers(<target> <header>...)
#   Precompiles the headers for the target's files, unless BOXPP_PRECOMPILE_HEADERS
#   is OFF.
function(boxpp_precompile_headers TARGET)
    if(BOXPP_PRECOMPILE_HEADERS)
        target_precompile_headers(${TARGET} PRIVATE ${ARGN})
    endif()
endfunction()
