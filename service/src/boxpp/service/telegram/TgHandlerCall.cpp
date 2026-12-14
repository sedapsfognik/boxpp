#include <functional>
#include <string>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/telegram/TgBotClient.hpp>
#include <boxpp/service/telegram/TgHandlerCall.hpp>
#include <boxpp/service/telegram/TgReplies.hpp>

namespace boxpp
{

void runTgHandler(BaseService& service, const TgRoute& route, const TgMessage& message, const std::function<void()>& handler) noexcept
{
  guardHandler("tgbot",
               route.label,
               handler,
               [&service, &route, &message](const std::string& /*what*/) noexcept
               {
                 service.getTgBot(route.bot).sendMessage(message.chatId, tgInternalErrorReply());
               });
}

namespace detail
{

void replyTgInvalidArguments(BaseService& service, const TgRoute& route, const TgMessage& message, const std::string& error) noexcept
{
  service.getTgBot(route.bot).sendMessage(message.chatId, tgInvalidArgsReply(error, route.usage));
}

} // namespace detail

} // namespace boxpp
