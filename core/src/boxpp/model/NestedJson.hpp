#pragma once

#include <functional>
#include <string>

#include <boxpp/adapters/IDataWriter.hpp>
#include <boxpp/model/WriteResult.hpp>

namespace boxpp
{

/// How a generated validator writes a nested model: as JSON text, handed to
/// IDataWriter::setRawJsonField. What `write` writes (Validator::write(model, writer))
/// through the application/json writer, as JSON text; the write's error otherwise.
/// Defined in NestedJson.cpp with the JSON adapter the build compiles, so a validator does
/// not compile a JSON library. An array field is written with JsonArrayText.
WriteResult<std::string> writeNestedJson(const std::function<WriteResult<>(IDataWriter&)>& write) noexcept;

} // namespace boxpp
