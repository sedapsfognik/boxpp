#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// What a generated client's call to an endpoint with no response body returns.
struct ClientVoidResult
{
  bool ok() const noexcept;

  std::optional<std::string> error;
  std::int32_t statusCode = 0;
};

} // namespace boxpp
