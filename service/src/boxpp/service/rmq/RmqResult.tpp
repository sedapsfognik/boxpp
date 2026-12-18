#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/rmq/RmqResult.hpp>

namespace boxpp
{

template<typename Model>
RmqResult<Model>::RmqResult(std::shared_ptr<Model> model) noexcept : model_(std::move(model))
                                                                   , strategy_(Strategy::ReplyTo)
{
}

template<typename Model>
RmqResult<Model>::RmqResult(std::shared_ptr<Model> model, std::string exchange, std::string routingKey) noexcept
  : model_(std::move(model))
  , strategy_(Strategy::Publish)
  , exchange_(std::move(exchange))
  , routingKey_(std::move(routingKey))
{
}

template<typename Model>
RmqResult<Model> RmqResult<Model>::makeError(std::string error) noexcept
{
  return RmqResult<Model>(std::move(error), false);
}

template<typename Model>
RmqResult<Model> RmqResult<Model>::makeRetry(std::string error) noexcept
{
  return RmqResult<Model>(std::move(error), true);
}

template<typename Model>
RmqResult<Model> RmqResult<Model>::of(const ServiceResult<Model>& outcome) noexcept
{
  if (outcome.value)
  {
    return RmqResult<Model>(std::make_shared<Model>(*outcome.value));
  }

  if (outcome.error)
  {
    return ofError(*outcome.error);
  }

  return makeError("a ServiceResult with neither a value nor a failure");
}

template<typename Model>
RmqResult<Model> RmqResult<Model>::ofError(const ServiceError& failure) noexcept
{
  return failure.type() == ServiceErrorType::Unavailable || failure.type() == ServiceErrorType::BadGateway ? makeRetry(errorText(failure))
                                                                                                           : makeError(errorText(failure));
}

template<typename Model>
bool RmqResult<Model>::isError() const noexcept
{
  return error_.has_value();
}

template<typename Model>
bool RmqResult<Model>::shouldRequeue() const noexcept
{
  return requeue_;
}

template<typename Model>
const std::optional<std::string>& RmqResult<Model>::getError() const noexcept
{
  return error_;
}

template<typename Model>
std::shared_ptr<Model> RmqResult<Model>::getModel() const noexcept
{
  return model_;
}

template<typename Model>
typename RmqResult<Model>::Strategy RmqResult<Model>::getStrategy() const noexcept
{
  return strategy_;
}

template<typename Model>
const std::string& RmqResult<Model>::getExchange() const noexcept
{
  return exchange_;
}

template<typename Model>
const std::string& RmqResult<Model>::getRoutingKey() const noexcept
{
  return routingKey_;
}

template<typename Model>
RmqResult<Model>::RmqResult(std::string error, const bool requeue) noexcept : error_(std::move(error))
                                                                            , requeue_(requeue)
{
}

} // namespace boxpp
