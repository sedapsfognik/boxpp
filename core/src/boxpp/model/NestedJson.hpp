#pragma once

#include <functional>
#include <string>

#include <boxpp/adapters/DataWriter.hpp>
#include <boxpp/model/WriteResult.hpp>

namespace boxpp
{

/// What `write` writes (Validator::write(model, writer)) through the application/json writer, as
/// compact JSON text; the write's error otherwise. How a generated validator writes a nested model
/// (handed to DataWriter::setRawJsonField) and how every model's toJson() writes itself. Defined in
/// NestedJson.cpp with the JSON adapter the build compiles, so generated code does not compile a JSON
/// library. An array field is written with JsonArrayText.
WriteResult<std::string> writeNestedJson(const std::function<WriteResult<>(DataWriter&)>& write) noexcept;

} // namespace boxpp
