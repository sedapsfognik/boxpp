#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace boxpp
{

/// What a generated client's call to an endpoint with a typed response model returns.
template<typename T>
struct ClientResult
{
  std::shared_ptr<const T> data;    ///< Deserialised response (null on error)
  std::optional<std::string> error; ///< Error message (nullopt on success)
  std::int32_t statusCode = 0;      ///< Raw HTTP status code

  bool ok() const noexcept;
};

} // namespace boxpp

#include "ClientResult.tpp"
