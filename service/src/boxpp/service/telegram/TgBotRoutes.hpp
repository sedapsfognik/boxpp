#pragma once

// TgBotRoutes.hpp — Telegram bot message handler registration.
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
//   BOXPP_TG_MESSAGE(MyService, Echo, msg)
//   {
//     // `model` is the Echo parsed from the command's arguments and validated;
//     // `msg` is the boxpp::TgMessage (chatId, fromUser, text, command, args);
//     // bot() is the bot that received it.
//     bot().sendMessage(msg.chatId, model.text());
//   }
//
//   BOXPP_TG_MESSAGE(MyService)              // plain text, unparsed: msg.text
//   { ... }
//
// The arguments are space-separated, one per field in order; when the last field
// is a string it takes the rest of the line. Arguments that do not parse or
// validate are answered with the error and the usage ("/echo <text…>"), and the
// body does not run. Start / end / execution time are logged around every handler.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/adapters/text/SpaceSeparatedStringReader.hpp>
#include <boxpp/service/HandlerGuard.hpp>
#include <boxpp/service/RouteCommon.hpp>
#include <boxpp/service/telegram/TgBotClient.hpp>
#include <boxpp/service/telegram/TgText.hpp>

#include <string_view>

// ---------------------------------------------------------------------------
// boxpp::tgParseMessage — parse a command's arguments (or plain text) into
// a model: space-separated values mapped onto the model's fields in order (the
// last one takes the rest of the line when restOfLine), then validated.
// ---------------------------------------------------------------------------
namespace boxpp
{
template<typename Model, typename Validator>
inline std::pair<std::shared_ptr<Model>, std::optional<std::string>> tgParseMessage(const std::string& text, bool restOfLine) noexcept
{
  Validator validator;
  boxpp::SpaceSeparatedStringReader reader(text, validator.fieldNames(), restOfLine);
  const auto [model, error] = Validator::create(reader);
  if (error)
  {
    return {nullptr, error};
  }
  return {model, std::nullopt};
}
} // namespace boxpp

// ---------------------------------------------------------------------------
// Per-service route registry: one entry per tgbot/<bot>/<Model> (a command) or
// tgbot/<bot>/text (plain text, command empty).
// ---------------------------------------------------------------------------
#define BOXPP_DEFINE_TG_ROUTE_TYPES(ServiceType, Registry)                                                                                                     \
  using ServiceType##_TgHandlerFn = std::function<void(ServiceType*, const boxpp::TgMessage&)>;                                                                \
  struct ServiceType##_TgRouteDef                                                                                                                              \
  {                                                                                                                                                            \
    std::string bot;         /* resources.tgbot name */                                                                                                        \
    std::string command;     /* without '/'; empty for the plain-text handler */                                                                               \
    std::string description; /* the command's text in the bot's menu */                                                                                        \
    std::string label;       /* bot/Model, for the logs */                                                                                                     \
    ServiceType##_TgHandlerFn handler;                                                                                                                         \
  };                                                                                                                                                           \
  inline std::vector<ServiceType##_TgRouteDef>& Registry()                                                                                                     \
  {                                                                                                                                                            \
    static std::vector<ServiceType##_TgRouteDef> routes;                                                                                                       \
    return routes;                                                                                                                                             \
  }

// Set the service context for TG route registration (used in each handler .cpp)
#define BOXPP_TG_ROUTES_CONTEXT(ServiceType)                                                                                                                   \
  BOXPP_DEFINE_TG_ROUTE_TYPES(ServiceType, ServiceType##TgRoutes)                                                                                              \
  namespace boxpp_tg_route_ctx                                                                                                                                 \
  {                                                                                                                                                            \
  using CurrentService = ServiceType;                                                                                                                          \
  inline auto& registry()                                                                                                                                      \
  {                                                                                                                                                            \
    return ServiceType##TgRoutes();                                                                                                                            \
  }                                                                                                                                                            \
  }

// Logging flags of one bot (its TgBotSettings).
namespace boxpp
{
template<typename SettingsPtr>
inline bool tgLogCommandsEnabled(const SettingsPtr& c) noexcept
{
  return c && c->log_commands().value_or(false);
}

template<typename SettingsPtr>
inline bool tgLogMessagesEnabled(const SettingsPtr& c) noexcept
{
  return c && c->log_messages().value_or(false);
}
} // namespace boxpp

// What the generated endpoint header says about the current endpoint.
#define BOXPP_TG_CURRENT(suffix) BOXPP_CONCAT(BOXPP_TG_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_TG_ENDPOINT, suffix))
#define BOXPP_TG_CURRENT_BOT BOXPP_TG_CURRENT(_BOT)
#define BOXPP_TG_CURRENT_COMMAND BOXPP_TG_CURRENT(_COMMAND)
#define BOXPP_TG_CURRENT_DESCRIPTION BOXPP_TG_CURRENT(_DESCRIPTION)
#define BOXPP_TG_CURRENT_USAGE BOXPP_TG_CURRENT(_USAGE)
#define BOXPP_TG_CURRENT_REST_OF_LINE BOXPP_TG_CURRENT(_REST_OF_LINE)
#define BOXPP_TG_CURRENT_LABEL BOXPP_TG_CURRENT(_LABEL)

// ---------------------------------------------------------------------------
// BOXPP_BIND_REGISTERED_TG_ROUTES — inside setupTgBotRoutes(): give every bot
// its commands (with their menu text) and its plain-text handler.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_BIND_REGISTERED_TG_ROUTES(ServiceType)                                                       \
  for (const auto& boxppTgRoute_ : ServiceType##TgRoutes())                                                \
  {                                                                                                        \
    ServiceType* const boxppTgSelf_ = this;                                                                \
    auto boxppTgCb_ = [boxppTgSelf_, boxppTgHandler_ = boxppTgRoute_.handler, boxppTgLabel_ = boxppTgRoute_.label, \
                       boxppTgIsCommand_ = !boxppTgRoute_.command.empty(),                                 \
                       boxppTgSettings_ = getTgBotSettings(boxppTgRoute_.bot)](const boxpp::TgMessage& msg) \
    {                                                                                                      \
      if (boxppTgIsCommand_ ? boxpp::tgLogCommandsEnabled(boxppTgSettings_)                              \
                            : boxpp::tgLogMessagesEnabled(boxppTgSettings_))                             \
        spdlog::info("[tgbot] {} from={} text={}", boxppTgLabel_, msg.fromUser, boxpp::bodyPreview(msg.text)); \
      boxppTgHandler_(boxppTgSelf_, msg);                                                                  \
    };                                                                                                     \
    if (boxppTgRoute_.command.empty())                                                                     \
      getTgBot(boxppTgRoute_.bot).onText(std::move(boxppTgCb_));                                           \
    else                                                                                                   \
      getTgBot(boxppTgRoute_.bot).onCommand(boxppTgRoute_.command, boxppTgRoute_.description, std::move(boxppTgCb_)); \
  }
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_TG_MESSAGE(Service, Model, msg) — a command (tgbot/<bot>/<Model>) or the
// plain-text handler with a model (tgbot/<bot>/text + application/sss): the
// text is parsed + validated into <Model> OUTSIDE the body.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_TG_MESSAGE_3(ServiceType, ModelType, msgVar)                                                         \
  BOXPP_TG_ROUTES_CONTEXT(ServiceType)                                                                             \
  namespace                                                                                                        \
  {                                                                                                                \
  struct BOXPP_CONCAT(TgMessageHelper_, __LINE__) : boxpp_tg_route_ctx::CurrentService                             \
  {                                                                                                                \
    boxpp::TgBotClient& bot() { return this->getTgBot(BOXPP_TG_CURRENT_BOT); }                                     \
    void handler([[maybe_unused]] const ModelType& model, [[maybe_unused]] const boxpp::TgMessage& msgVar);\
  };                                                                                                               \
  struct BOXPP_CONCAT(TgMessageReg_, __LINE__)                                                                     \
  {                                                                                                                \
    BOXPP_CONCAT(TgMessageReg_, __LINE__)()                                                                        \
    {                                                                                                              \
      boxpp_tg_route_ctx::registry().push_back(                                                                    \
        { BOXPP_TG_CURRENT_BOT, BOXPP_TG_CURRENT_COMMAND, BOXPP_TG_CURRENT_DESCRIPTION, BOXPP_TG_CURRENT_LABEL,     \
          [](boxpp_tg_route_ctx::CurrentService* self, const boxpp::TgMessage& boxppTgMsg_)                        \
          {                                                                                                        \
            constexpr bool boxppIsCommand_ = std::string_view(BOXPP_TG_CURRENT_COMMAND).size() > 0;               \
            const auto [boxppModel_, boxppErr_] = boxpp::tgParseMessage<ModelType, ModelType##Validator>(     \
              boxppIsCommand_ ? boxppTgMsg_.args : boxppTgMsg_.text, BOXPP_TG_CURRENT_REST_OF_LINE);              \
            if (boxppErr_ || !boxppModel_)                                                                         \
            {                                                                                                      \
              self->getTgBot(BOXPP_TG_CURRENT_BOT)                                                                 \
                .sendMessage(boxppTgMsg_.chatId,                                                                   \
                             boxpp::tgInvalidArgsReply(boxppErr_.value_or("invalid"), BOXPP_TG_CURRENT_USAGE));   \
              return;                                                                                              \
            }                                                                                                      \
            boxpp::ScopedHandlerLog boxppHandlerLog_("tgbot", BOXPP_TG_CURRENT_LABEL);                             \
            boxpp::guardHandler(                                                                                                                       \
              "tgbot", BOXPP_TG_CURRENT_LABEL,                                                                                                         \
              [&] { reinterpret_cast<BOXPP_CONCAT(TgMessageHelper_, __LINE__)*>(self)->handler(*boxppModel_, boxppTgMsg_); }, /* safe: the empty route helper, see service-runtime.md */ \
              [&](std::string) noexcept { self->getTgBot(BOXPP_TG_CURRENT_BOT).sendMessage(boxppTgMsg_.chatId, boxpp::kTgInternalErrorReply); });      \
          } });                                                                                                    \
    }                                                                                                              \
  };                                                                                                               \
  static BOXPP_CONCAT(TgMessageReg_, __LINE__) BOXPP_CONCAT(tgMessageRegInstance_, __LINE__);                      \
  }                                                                                                                \
  void BOXPP_CONCAT(TgMessageHelper_, __LINE__)::handler([[maybe_unused]] const ModelType& model,                 \
                                                         [[maybe_unused]] const boxpp::TgMessage& msgVar)
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_TG_MESSAGE(Service) — the plain-text handler without a model
// (tgbot/<bot>/text): the body gets `msg` and reads msg.text itself.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_TG_MESSAGE_1(ServiceType)                                                       \
  BOXPP_TG_ROUTES_CONTEXT(ServiceType)                                                         \
  namespace                                                                                    \
  {                                                                                            \
  struct BOXPP_CONCAT(TgMessageHelper_, __LINE__) : boxpp_tg_route_ctx::CurrentService         \
  {                                                                                            \
    boxpp::TgBotClient& bot() { return this->getTgBot(BOXPP_TG_CURRENT_BOT); }                 \
    void handler(const boxpp::TgMessage& msg);                                        \
  };                                                                                           \
  struct BOXPP_CONCAT(TgMessageReg_, __LINE__)                                                 \
  {                                                                                            \
    BOXPP_CONCAT(TgMessageReg_, __LINE__)()                                                    \
    {                                                                                          \
      static_assert(std::string_view(BOXPP_TG_CURRENT_COMMAND).empty(),                        \
                    "a command takes its message model: BOXPP_TG_MESSAGE(Service, Model, msg)"); \
      boxpp_tg_route_ctx::registry().push_back(                                                \
        { BOXPP_TG_CURRENT_BOT, "", "", BOXPP_TG_CURRENT_LABEL,                                \
          [](boxpp_tg_route_ctx::CurrentService* self, const boxpp::TgMessage& msg)            \
          {                                                                                    \
            boxpp::ScopedHandlerLog boxppHandlerLog_("tgbot", BOXPP_TG_CURRENT_LABEL);         \
            boxpp::guardHandler(                                                                                                                       \
              "tgbot", BOXPP_TG_CURRENT_LABEL,                                                                                                         \
              [&] { reinterpret_cast<BOXPP_CONCAT(TgMessageHelper_, __LINE__)*>(self)->handler(msg); }, /* safe: the empty route helper, see service-runtime.md */ \
              [&](std::string) noexcept { self->getTgBot(BOXPP_TG_CURRENT_BOT).sendMessage(msg.chatId, boxpp::kTgInternalErrorReply); });              \
          } });                                                                                \
    }                                                                                          \
  };                                                                                           \
  static BOXPP_CONCAT(TgMessageReg_, __LINE__) BOXPP_CONCAT(tgMessageRegInstance_, __LINE__);  \
  }                                                                                            \
  void BOXPP_CONCAT(TgMessageHelper_, __LINE__)::handler(const boxpp::TgMessage& msg)
// clang-format on

// BOXPP_TG_MESSAGE — dispatches by argument count:
//   BOXPP_TG_MESSAGE(Service)                    -> plain text, unparsed
//   BOXPP_TG_MESSAGE(Service, Model, msgVar)     -> a command / plain text parsed into Model
#define BOXPP_TG_MESSAGE_PICK(_1, _2, _3, NAME, ...) NAME
#define BOXPP_TG_MESSAGE(...) BOXPP_TG_MESSAGE_PICK(__VA_ARGS__, BOXPP_TG_MESSAGE_3, BOXPP_TG_MESSAGE_2, BOXPP_TG_MESSAGE_1)(__VA_ARGS__)
