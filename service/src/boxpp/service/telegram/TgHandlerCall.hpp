#pragma once

#include <functional>

#include <boxpp/service/telegram/TgMessage.hpp>
#include <boxpp/service/telegram/TgRoute.hpp>

namespace boxpp
{

class BaseService;

/// Runs a BOXPP_TG_MESSAGE handler that takes a model on one message of its route: the command's
/// arguments (or, for the plain-text handler, the whole text) are read into Model, space-separated
/// values onto its fields in order (the last one takes the rest of the line when the route says so),
/// and validated. Arguments that don't are answered with the error and the route's usage, and the
/// handler does not run. Otherwise runTgHandler runs handler(model).
template<typename Model, typename Validator, typename Handler>
void callTgHandler(BaseService& service, const TgRoute& route, const TgMessage& message, Handler&& handler) noexcept;

/// Runs a handler inside guardHandler: an exception is answered "something went wrong" in the chat
/// (the exception text is only logged).
void runTgHandler(BaseService& service, const TgRoute& route, const TgMessage& message, const std::function<void()>& handler) noexcept;

namespace detail
{

/// The reply to arguments that don't parse or validate: the error and the route's usage.
void replyTgInvalidArguments(BaseService& service, const TgRoute& route, const TgMessage& message, const std::string& error) noexcept;

} // namespace detail

} // namespace boxpp

#include <boxpp/service/telegram/TgHandlerCall.tpp>
