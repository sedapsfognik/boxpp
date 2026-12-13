#pragma once

#include <string>

#include <boxpp/adapters/text/SpaceSeparatedStringReader.hpp>
#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/service/telegram/TgHandlerCall.hpp>

namespace boxpp
{

template<typename Model, typename Validator, typename Handler>
void callTgHandler(BaseService& service, const TgRoute& route, const TgMessage& message, Handler&& handler) noexcept
{
  Validator validator;
  SpaceSeparatedStringReader reader(route.command.empty() ? message.text : message.args, validator.fieldNames(), route.restOfLine);
  const CreateResult<Model> arguments = Validator::create(reader);
  if (arguments.error || !arguments.model)
  {
    detail::replyTgInvalidArguments(service, route, message, arguments.error.value_or("invalid"));
    return;
  }
  runTgHandler(service,
               route,
               message,
               [&handler, &arguments]()
               {
                 handler(*arguments.model);
               });
}

} // namespace boxpp
