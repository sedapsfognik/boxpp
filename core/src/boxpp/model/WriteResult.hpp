#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// Result of a write() operation.
/// - error: validation or write error message
/// - id:    inserted/affected row id (SQL inserts)
/// - data:  serialized output object (JSON, protobuf, etc.) — present when DataT != void
template<typename DataT = void>
struct WriteResult
{
  std::optional<std::string> error = std::nullopt;
  std::optional<int64_t> id        = std::nullopt;
  std::optional<DataT> data        = std::nullopt;

  bool ok() const noexcept;
};

/// A write into a writer the caller holds: nothing comes back but the id.
template<>
struct WriteResult<void>
{
  std::optional<std::string> error = std::nullopt;
  std::optional<int64_t> id        = std::nullopt;

  bool ok() const noexcept;
};

} // namespace boxpp

#include "WriteResult.tpp"
