#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/ws/WsResult.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

template<typename T>
WsResult<T>::WsResult(std::shared_ptr<T> model) noexcept : model_(std::move(model))
{
}

template<typename T>
WsResult<T> WsResult<T>::makeError(std::string error, const std::int32_t code) noexcept
{
  return WsResult<T>(std::move(error), code);
}

template<typename T>
WsResult<T> WsResult<T>::of(const ServiceResult<T>& outcome) noexcept
{
  if (outcome.value)
  {
    return WsResult<T>(std::make_shared<T>(*outcome.value));
  }

  if (outcome.error)
  {
    return ofError(*outcome.error);
  }

  spdlog::error("[ws] a ServiceResult with neither a value nor a failure");
  return makeError("internal error", 500);
}

template<typename T>
WsResult<T> WsResult<T>::ofError(const ServiceError& failure) noexcept
{
  if (failure.type() == ServiceErrorType::Internal)
  {
    spdlog::error("[ws] {}", errorText(failure));
    return makeError("internal error", 500);
  }

  return makeError(failure.message(), errorStatus(failure.type()));
}

template<typename T>
bool WsResult<T>::isError() const noexcept
{
  return error_.has_value();
}

template<typename T>
const std::optional<std::string>& WsResult<T>::getError() const noexcept
{
  return error_;
}

template<typename T>
std::int32_t WsResult<T>::getCode() const noexcept
{
  return code_;
}

template<typename T>
std::shared_ptr<T> WsResult<T>::getModel() const noexcept
{
  return model_;
}

template<typename T>
WsResult<T>::WsResult(std::string error, const std::int32_t code) noexcept : error_(std::move(error))
                                                                           , code_(code)
{
}

} // namespace boxpp
