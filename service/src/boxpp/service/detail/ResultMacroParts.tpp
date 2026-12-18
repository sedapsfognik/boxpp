#pragma once

#include <utility>

#include <boxpp/Fatal.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace boxpp::detail
{

template<typename T>
bool gotThrough(const StorageResult<T>& result) noexcept
{
  return result.ok();
}

template<typename T>
bool gotThrough(const ServiceResult<T>& result) noexcept
{
  return result.ok();
}

template<typename T>
bool gotThrough(const ServiceClientResult<T>& result) noexcept
{
  return result.ok();
}

template<typename T>
ServiceError unavailableFailure(const StorageResult<T>& result) noexcept
{
  const ServiceError failure = asServiceError(errorOf(result));
  return statusError(503, failure.message(), failure.code());
}

template<typename T>
ServiceError callFailure(const StorageResult<T>& result) noexcept
{
  return unavailableFailure(result);
}

template<typename T>
ServiceError callFailure(const ServiceResult<T>& result) noexcept
{
  return result.error ? *result.error : internal("the operation failed without a reason");
}

template<typename T>
ServiceError callFailure(const ServiceClientResult<T>& result) noexcept
{
  return serviceCallFailure(result.statusCode, result.error);
}

template<typename T>
bool hasValue(const StorageResult<std::optional<T>>& result) noexcept
{
  return result.value && result.value->has_value();
}

template<typename T>
bool hasValue(const StorageResult<std::vector<T>>& result) noexcept
{
  return result.value && !result.value->empty();
}

template<typename T>
bool hasValue(const StorageResult<T>& /*result*/) noexcept
{
  return true;
}

template<typename T>
bool hasValue(const ServiceResult<std::optional<T>>& result) noexcept
{
  return result.value && result.value->has_value();
}

template<typename T>
bool hasValue(const ServiceResult<std::vector<T>>& result) noexcept
{
  return result.value && !result.value->empty();
}

template<typename T>
bool hasValue(const ServiceResult<T>& /*result*/) noexcept
{
  return true;
}

template<typename T>
bool hasValue(const ServiceClientResult<std::optional<T>>& result) noexcept
{
  return result.data && result.data->has_value();
}

template<typename T>
bool hasValue(const ServiceClientResult<std::vector<T>>& result) noexcept
{
  return result.data && !result.data->empty();
}

template<typename T>
bool hasValue(const ServiceClientResult<T>& /*result*/) noexcept
{
  return true;
}

template<typename T>
T valueOfCall(StorageResult<T>&& result) noexcept
{
  if (!result.value)
  {
    fatal("boxpp result macros: a storage call's value read before it got through");
  }

  return std::move(*result.value);
}

template<typename T>
T valueOfCall(ServiceResult<T>&& result) noexcept
{
  if (!result.value)
  {
    fatal("boxpp result macros: an operation's value read before it succeeded");
  }

  return std::move(*result.value);
}

template<typename T>
T valueOfCall(ServiceClientResult<T>&& result) noexcept
{
  if (!result.data)
  {
    fatal("boxpp result macros: another service's answer read before it got through");
  }

  return *result.data;
}

template<typename T>
T valueInside(StorageResult<std::optional<T>>&& result) noexcept
{
  if (!result.value || !result.value->has_value())
  {
    fatal("boxpp result macros: a missing value read");
  }

  return std::move(**result.value);
}

template<typename T>
T valueInside(StorageResult<T>&& result) noexcept
{
  return valueOfCall(std::move(result));
}

template<typename T>
T valueInside(ServiceResult<std::optional<T>>&& result) noexcept
{
  if (!result.value || !result.value->has_value())
  {
    fatal("boxpp result macros: a missing value read");
  }

  return std::move(**result.value);
}

template<typename T>
T valueInside(ServiceResult<T>&& result) noexcept
{
  return valueOfCall(std::move(result));
}

template<typename Code>
ServiceError noValue(const std::uint16_t status, const Code code, const std::string& message) noexcept
{
  return statusError(status, code, message);
}

template<typename T>
T valueInside(ServiceClientResult<std::optional<T>>&& result) noexcept
{
  if (!result.data || !result.data->has_value())
  {
    fatal("boxpp result macros: a missing value read");
  }

  return **result.data;
}

template<typename T>
T valueInside(ServiceClientResult<T>&& result) noexcept
{
  return valueOfCall(std::move(result));
}

} // namespace boxpp::detail
