#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace boxpp
{

/// What a generated client of another boxpp service returns for an endpoint with a typed response model.
/// The same fields as ClientResult, a type of its own: the result macros (TRY, OR_<status>) read the
/// answer of one of our services by boxpp's contract between services, and a third party's ClientResult
/// doesn't compile with them (docs/proposals/ERROR_MACROS.md, decisions 13–16).
template<typename T>
struct ServiceClientResult
{
  bool ok() const noexcept;

  std::shared_ptr<const T> data;    ///< Deserialised response (null on error)
  std::optional<std::string> error; ///< Error message (nullopt on success)
  std::int32_t statusCode = 0;      ///< Raw HTTP status code: 0 for no answer, 400 for a request the client refused to send
};

} // namespace boxpp

#include "ServiceClientResult.tpp"
