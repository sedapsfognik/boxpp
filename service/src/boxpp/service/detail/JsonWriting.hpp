#pragma once

// Writing models as JSON text for serializeModel (ModelSerialization.hpp). Defined once in the
// runtime, so a file that registers handlers compiles no JSON library.

#include <cstdint>
#include <functional>
#include <string>

#include <boxpp/adapters/IDataWriter.hpp>
#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/model/WriteResult.hpp>

#include <string_view>

namespace boxpp::detail
{

/// The JSON text (`data`) of what `write` writes through the JSON writer registered for
/// `mimeType`, or the error ("Serialization error: …").
WriteResult<std::string> writeJson(std::string_view mimeType, const std::function<WriteResult<>(IDataWriter&)>& write) noexcept;

/// A JSON list of `count` elements, element i written by write(i, writer).
WriteResult<std::string>
writeJsonList(std::string_view mimeType, std::uint64_t count, const std::function<WriteResult<>(std::uint64_t, IDataWriter&)>& write) noexcept;

} // namespace boxpp::detail
