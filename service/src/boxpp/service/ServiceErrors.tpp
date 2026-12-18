#pragma once

namespace boxpp
{

template<typename Code>
ServiceError statusError(const std::uint16_t status, const Code code, const std::string& message) noexcept
{
  return statusError(status, message, toStringStd(code));
}

} // namespace boxpp
