#pragma once

#include <optional>
#include <string>

namespace boxpp
{

template<typename Code>
ServiceError statusError(const std::uint16_t status, const Code code, const std::string& message) noexcept
{
  return statusError(status, message, std::optional<std::string>(errorCodeText(code)));
}

template<typename Code>
std::string errorCodeText(const Code code) noexcept
{
  return toStringStd(code);
}

} // namespace boxpp
