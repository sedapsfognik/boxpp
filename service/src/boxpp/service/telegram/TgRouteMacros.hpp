#pragma once

// BOXPP_TG_MESSAGE — the handler of one Telegram bot message.
//
// Each resources.tgbot name is a bot; a bot takes the messages of one family.
// The family base declares the command field, every message fixes it:
//
//   name: MainCommand                      name: Echo
//   type: object                           type: MainCommand
//   properties:                            description: Echo a text back   # the bot menu's text
//     command:                             properties:
//       type: string                         command: {const: echo}
//       pattern: "^[a-z0-9_]{1,32}$"         text: {type: string}
//       unique: override
//
// and the service spec says which bot takes it, plus the bot's plain-text handler:
//
//   tgbot/main/Echo:                       ->  endpoints/TgMainEcho.hpp   ("/echo hello there")
//     operationId: handleTgMainEcho
//   tgbot/main/text:                       ->  endpoints/TgMainText.hpp   (any text that is not a command)
//     operationId: handleTgMainText
//
// The handler .cpp (one per file):
//
//   #include "generated/cpp/service/MyService/endpoints/TgMainEcho.hpp"
//   BOXPP_TG_MESSAGE(MyService, boxpp::TgMessage msg, Echo model)
//   {
//     // `model` is the Echo parsed from the command's arguments and validated;
//     // `msg` is the boxpp::TgMessage (chatId, fromUser, text, command, args);
//     // bot() is the bot that received it.
//     bot().sendMessage(msg.chatId, model.text());
//   }
//
//   BOXPP_TG_MESSAGE(MyService, boxpp::TgMessage msg)   // plain text, unparsed: msg.text
//   { ... }
//
// The arguments are space-separated, one per field in order; when the last field
// is a string it takes the rest of the line. Arguments that do not parse or
// validate are answered with the error and the usage ("/echo <text…>"), and the
// body does not run (boxpp::callTgHandler, TgHandlerCall.hpp).

#include <boxpp/service/RouteHelper.hpp>
#include <boxpp/service/RouteMacros.hpp>
#include <boxpp/service/RouteRegistry.hpp>
#include <boxpp/service/telegram/TgBotClient.hpp>
#include <boxpp/service/telegram/TgHandlerCall.hpp>
#include <boxpp/service/telegram/TgMessage.hpp>
#include <boxpp/service/telegram/TgRoute.hpp>

#include <string_view>
#include <type_traits>

// What the generated endpoint header says about the current endpoint.
#define BOXPP_TG_CURRENT(suffix) BOXPP_CONCAT(BOXPP_TG_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_TG_ENDPOINT, suffix))
#define BOXPP_TG_CURRENT_BOT BOXPP_TG_CURRENT(_BOT)
#define BOXPP_TG_CURRENT_COMMAND BOXPP_TG_CURRENT(_COMMAND)
#define BOXPP_TG_CURRENT_DESCRIPTION BOXPP_TG_CURRENT(_DESCRIPTION)
#define BOXPP_TG_CURRENT_USAGE BOXPP_TG_CURRENT(_USAGE)
#define BOXPP_TG_CURRENT_REST_OF_LINE BOXPP_TG_CURRENT(_REST_OF_LINE)
#define BOXPP_TG_CURRENT_LABEL BOXPP_TG_CURRENT(_LABEL)

// The kinds a Telegram handler takes: the message as received, `msg` (a boxpp::TgMessage, first), and
// the model read from it, `model`.
#define BOXPP_TG_TAKES_msg true
#define BOXPP_TG_TAKES_model true
#define BOXPP_TG_CHECK_MESSAGE_(MessageType, messageName)                                                                                                      \
  static_assert(std::is_same_v<MessageType, boxpp::TgMessage> && BOXPP_TG_TAKES_##messageName,                                                                 \
                "a Telegram handler takes the message first, as `boxpp::TgMessage msg`");

// The route helper of the handler on the current line (RouteHelper.hpp).
#define BOXPP_TG_HELPER_ BOXPP_CONCAT(TgRouteHelper_, __LINE__)

// The fields of the current endpoint's route but its handler (both forms below).
#define BOXPP_TG_ROUTE_FIELDS_                                                                                                                                 \
  .bot = BOXPP_TG_CURRENT_BOT, .command = BOXPP_TG_CURRENT_COMMAND, .description = BOXPP_TG_CURRENT_DESCRIPTION, .usage = BOXPP_TG_CURRENT_USAGE,              \
  .restOfLine = BOXPP_TG_CURRENT_REST_OF_LINE, .label = BOXPP_TG_CURRENT_LABEL

// BOXPP_TG_MESSAGE(Service, boxpp::TgMessage msg, Model model): a command (tgbot/<bot>/<Model>), or the plain-text handler
// with a model (tgbot/<bot>/text + application/sss). Expands to, in order:
//   1. TgRouteHelper_<line>: a struct that derives from Service and declares the handler,
//      `void handler(const Model& model, const boxpp::TgMessage& msg)`, and bot(), the bot of the
//      endpoint;
//   2. a constant whose initialiser registers the message for Service (boxpp::registerRoute): the
//      bot, command, menu text, usage and label from the endpoint header, and a route function
//      that reads the model and runs the handler through boxpp::callTgHandler;
//   3. the start of the handler's definition: the braces after the macro are its body.
#define BOXPP_TG_MESSAGE_WITH_MODEL_(ServiceType, MessageType, messageName, ModelType, modelName)                                                              \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  BOXPP_TG_CHECK_MESSAGE_(MessageType, messageName)                                                                                                            \
  static_assert(BOXPP_TG_TAKES_##modelName,                                                                                                                    \
                "a Telegram handler takes the message's model as `model`: BOXPP_TG_MESSAGE(Service, boxpp::TgMessage msg, Model model)");                      \
  struct BOXPP_TG_HELPER_ : ServiceType                                                                                                                        \
  {                                                                                                                                                            \
    boxpp::TgBotClient& bot()                                                                                                                                  \
    {                                                                                                                                                          \
      return this->getTgBot(BOXPP_TG_CURRENT_BOT);                                                                                                             \
    }                                                                                                                                                          \
    void handler([[maybe_unused]] const ModelType& modelName, [[maybe_unused]] const boxpp::TgMessage& messageName);                                           \
  };                                                                                                                                                           \
  [[maybe_unused]] const bool BOXPP_CONCAT(tgRouteRegistered_, __LINE__) = boxpp::registerRoute<ServiceType>(boxpp::TgRoute{                                   \
    BOXPP_TG_ROUTE_FIELDS_,                                                                                                                                    \
    .handler = [](boxpp::BaseService& service, const boxpp::TgRoute& route, const boxpp::TgMessage& message)                                                   \
    {                                                                                                                                                          \
      boxpp::callTgHandler<ModelType, ModelType##Validator>(                                                                                                   \
        service,                                                                                                                                               \
        route,                                                                                                                                                 \
        message,                                                                                                                                               \
        [&service, &message](const ModelType& model)                                                                                                           \
        {                                                                                                                                                      \
          boxpp::asRouteHelper<BOXPP_TG_HELPER_>(static_cast<ServiceType&>(service)).handler(model, message);                                                  \
        });                                                                                                                                                    \
    }});                                                                                                                                                       \
  }                                                                                                                                                            \
  void BOXPP_TG_HELPER_::handler([[maybe_unused]] const ModelType& modelName, [[maybe_unused]] const boxpp::TgMessage& messageName)

// BOXPP_TG_MESSAGE(Service, boxpp::TgMessage msg): the plain-text handler without a model (tgbot/<bot>/text); the body
// gets `msg` and reads msg.text itself. Expands like the form above, with
// `void handler(const boxpp::TgMessage& msg)` run through boxpp::runTgHandler.
#define BOXPP_TG_MESSAGE_TEXT_(ServiceType, MessageType, messageName)                                                                                          \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  BOXPP_TG_CHECK_MESSAGE_(MessageType, messageName)                                                                                                            \
  static_assert(std::string_view(BOXPP_TG_CURRENT_COMMAND).empty(),                                                                                            \
                "a command takes its message model: BOXPP_TG_MESSAGE(Service, boxpp::TgMessage msg, Model model)");                                            \
  struct BOXPP_TG_HELPER_ : ServiceType                                                                                                                        \
  {                                                                                                                                                            \
    boxpp::TgBotClient& bot()                                                                                                                                  \
    {                                                                                                                                                          \
      return this->getTgBot(BOXPP_TG_CURRENT_BOT);                                                                                                             \
    }                                                                                                                                                          \
    void handler(const boxpp::TgMessage& messageName);                                                                                                         \
  };                                                                                                                                                           \
  [[maybe_unused]] const bool BOXPP_CONCAT(tgRouteRegistered_, __LINE__) = boxpp::registerRoute<ServiceType>(boxpp::TgRoute{                                   \
    BOXPP_TG_ROUTE_FIELDS_,                                                                                                                                    \
    .handler = [](boxpp::BaseService& service, const boxpp::TgRoute& route, const boxpp::TgMessage& message)                                                   \
    {                                                                                                                                                          \
      boxpp::runTgHandler(service,                                                                                                                             \
                          route,                                                                                                                               \
                          message,                                                                                                                             \
                          [&service, &message]()                                                                                                               \
                          {                                                                                                                                    \
                            boxpp::asRouteHelper<BOXPP_TG_HELPER_>(static_cast<ServiceType&>(service)).handler(message);                                       \
                          });                                                                                                                                  \
    }});                                                                                                                                                       \
  }                                                                                                                                                            \
  void BOXPP_TG_HELPER_::handler(const boxpp::TgMessage& messageName)

// The handler's parameters, written like C++ ones and split into type and kind (RouteMacros.hpp):
//   BOXPP_TG_MESSAGE(Service, boxpp::TgMessage msg)               → plain text, unparsed
//   BOXPP_TG_MESSAGE(Service, boxpp::TgMessage msg, Model model)  → a command, or plain text read into Model
// The service alone picks BOXPP_TG_MESSAGE_ARITY_ERROR_, which does not exist: a compile error.
#define BOXPP_TG_MESSAGE_1_(ServiceType, p1) BOXPP_CALL_(BOXPP_TG_MESSAGE_TEXT_, (ServiceType, BOXPP_SPLIT_(p1)))
#define BOXPP_TG_MESSAGE_2_(ServiceType, p1, p2) BOXPP_CALL_(BOXPP_TG_MESSAGE_WITH_MODEL_, (ServiceType, BOXPP_SPLIT_(p1), BOXPP_SPLIT_(p2)))
#define BOXPP_TG_MESSAGE_PICK_(_1, _2, _3, NAME, ...) NAME
#define BOXPP_TG_MESSAGE(...) BOXPP_TG_MESSAGE_PICK_(__VA_ARGS__, BOXPP_TG_MESSAGE_2_, BOXPP_TG_MESSAGE_1_, BOXPP_TG_MESSAGE_ARITY_ERROR_)(__VA_ARGS__)
