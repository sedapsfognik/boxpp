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
  bool ok() const noexcept;

  std::optional<std::string> error = std::nullopt;
  std::optional<int64_t> id        = std::nullopt;
  std::optional<DataT> data        = std::nullopt;
};

/// A write into a writer the caller holds: nothing comes back but the id.
template<>
struct WriteResult<void>
{
  bool ok() const noexcept;

  std::optional<std::string> error = std::nullopt;
  std::optional<int64_t> id        = std::nullopt;
};

} // namespace boxpp

#include "WriteResult.tpp"
