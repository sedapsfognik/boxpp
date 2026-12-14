#pragma once

#include <cstdint>
#include <string>

#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/model/WriteResult.hpp>
#include <boxpp/service/rmq/RmqAck.hpp>
#include <boxpp/service/rmq/RmqResult.hpp>
#include <boxpp/service/rmq/RmqRoute.hpp>

namespace boxpp
{

class BaseService;

/// Runs a BOXPP_RMQ handler on one message of its route:
///   1. the body is validated as Model; a body that does not validate is nacked (not requeued) and
///      the handler does not run;
///   2. handler(model) runs inside guardHandler (an exception becomes an error result) and is
///      timed;
///   3. finishRmqMessage acks or nacks the message by the handler's RmqResult<Response>.
template<typename Model, typename Validator, typename Response, typename ResponseValidator, typename Handler>
void callRmqHandler(BaseService& service, const RmqRoute& route, const std::string& body, std::uint64_t deliveryTag, Handler&& handler) noexcept;

/// After the handler: an error result is nacked (and requeued when the result says so); otherwise
/// the response model, written by ResponseValidator with debug_data, is published (to the route's
/// response exchange and routing key, or to the result's own), then the message is acked. A
/// response that can't be written is nacked.
template<typename Response, typename ResponseValidator>
void finishRmqMessage(
  BaseService& service, const RmqRoute& route, const RmqResult<Response>& result, std::uint64_t deliveryTag, double handlerMilliseconds) noexcept;

/// After a handler without a `response:` (RmqAck): ack, or nack an error. Nothing is published.
template<>
void finishRmqMessage<void, void>(
  BaseService& service, const RmqRoute& route, const RmqAck& result, std::uint64_t deliveryTag, double handlerMilliseconds) noexcept;

namespace detail
{

// What callRmqHandler and finishRmqMessage do with a message, compiled once.

/// Nacks the message (requeued when `requeue`) and logs why.
void nackRmqMessage(BaseService& service, const RmqRoute& route, std::uint64_t deliveryTag, const std::string& error, bool requeue) noexcept;

/// Publishes the written response with debug_data and acks the message; nacks it when the response
/// could not be written.
void publishRmqResponse(BaseService& service,
                        const RmqRoute& route,
                        std::uint64_t deliveryTag,
                        const std::string& exchange,
                        const std::string& routingKey,
                        const WriteResult<std::string>& written,
                        double handlerMilliseconds) noexcept;

} // namespace detail

} // namespace boxpp

#include <boxpp/service/rmq/RmqHandlerCall.tpp>
