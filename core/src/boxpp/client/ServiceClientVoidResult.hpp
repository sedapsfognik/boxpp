#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// What a generated client of another boxpp service returns for an endpoint with no response body
/// (ServiceClientResult's, without a value).
struct ServiceClientVoidResult
{
  bool ok() const noexcept;

  std::optional<std::string> error;
  std::int32_t statusCode = 0; ///< Raw HTTP status code: 0 for no answer, 400 for a request the client refused to send
};

} // namespace boxpp
