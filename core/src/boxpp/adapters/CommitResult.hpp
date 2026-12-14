#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// What IDataWriter::commit() did: the row id a database write stored (an INSERT's new id,
/// an UPDATE's id), or the error that stopped it. A writer that only builds a document
/// (JSON, protobuf) commits nothing and returns {}.
struct CommitResult
{
  std::optional<int64_t> id        = std::nullopt;
  std::optional<std::string> error = std::nullopt;

  bool ok() const noexcept;
};

} // namespace boxpp
