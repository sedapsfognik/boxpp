#pragma once

#include <cstdint>
#include <string>

#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/model/WriteResult.hpp>
#include <boxpp/service/ws/WsMessage.hpp>
#include <boxpp/service/ws/WsRoute.hpp>
#include <boxpp/service/ws/WsServer.hpp>

namespace boxpp
{

class BaseService;

/// Runs a BOXPP_WS handler on one message of its route:
///   1. the message's data is validated as Model; data that does not validate gets a 400 error
///      reply and the handler does not run;
///   2. handler(model) runs inside guardHandler (an exception becomes a 500 error reply) and is
///      timed;
///   3. its WsResult<Response> is the reply: the model written by ResponseValidator, with
///      debug_data, or the result's error. A model that can't be written is a 500 error reply.
template<typename Model, typename Validator, typename Response, typename ResponseValidator, typename Handler>
void callWsHandler(BaseService& service, const WsRoute& route, const WsServer::Connection& connection, const WsMessage& message, Handler&& handler) noexcept;

namespace detail
{

// The replies callWsHandler sends, compiled once.

/// The 400 error reply to data that does not validate as the handler's model.
void replyWsInvalidData(
  BaseService& service, const WsRoute& route, const WsServer::Connection& connection, const WsMessage& message, std::string error) noexcept;

/// The error reply of a handler's error result.
void replyWsError(BaseService& service,
                  const WsRoute& route,
                  const WsServer::Connection& connection,
                  const WsMessage& message,
                  std::int32_t code,
                  const std::string& error) noexcept;

/// The reply with the handler's written model and debug_data; a 500 error reply when it could not
/// be written.
void replyWsData(BaseService& service,
                 const WsRoute& route,
                 const WsServer::Connection& connection,
                 const WsMessage& message,
                 const WriteResult<std::string>& written,
                 double handlerMilliseconds) noexcept;

} // namespace detail

} // namespace boxpp

#include <boxpp/service/ws/WsHandlerCall.tpp>
