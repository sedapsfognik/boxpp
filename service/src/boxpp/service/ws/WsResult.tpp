#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <boxpp/service/Failures.hpp>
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

  if (outcome.failure)
  {
    return failed(*outcome.failure);
  }

  spdlog::error("[ws] a ServiceResult with neither a value nor a failure");
  return makeError("internal error", 500);
}

template<typename T>
WsResult<T> WsResult<T>::failed(const Failure& failure) noexcept
{
  if (failure.kind() == FailureKind::Internal)
  {
    spdlog::error("[ws] {}", failureText(failure));
    return makeError("internal error", 500);
  }

  return makeError(failure.message(), failureStatus(failure.kind()));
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
