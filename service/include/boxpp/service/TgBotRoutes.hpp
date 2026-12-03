#pragma once

// TgBotRoutes.hpp — Telegram bot command / message registration infrastructure.
//
// Mirrors WsRoutes.hpp / ChronRoutes.hpp but for the Telegram bot. Handlers are
// declared in the service spec and their identifiers come from a generated
// endpoint header (exactly like ws / rmq / chron):
//
//   tgbot/command/start:           ->  endpoints/TgCommandStart.hpp       (a command handler)
//   tgbot/message/PercentPerPlayer ->  endpoints/TgMessagePercentPerPlayer.hpp (a typed message handler)
//
// Usage in a handler .cpp (one handler per file):
//
//   // command handler — responds to "/start"
//   #include "generated/cpp/service/MyService/endpoints/TgCommandStart.hpp"
//   BOXPP_TG_COMMAND(MyService)
//   {
//     // `this` is MyService* — bot() (this endpoint's bot), cacheRedis(), getSettings(), ...
//     // `msg` is const boxpp::TgMessage& — msg.chatId, msg.fromUser, msg.text, ...
//     bot().sendMessage(msg.chatId, "Hello!");
//   }
//
//   // message handler — text parsed into a model OUTSIDE the body
//   #include "generated/cpp/service/MyService/endpoints/TgMessagePercentPerPlayer.hpp"
//   BOXPP_TG_MESSAGE(MyService, PercentPerPlayer, msg)
//   {
//     // `model` is the parsed+validated PercentPerPlayer; `msg` is the TgMessage
//     bot().sendMessage(msg.chatId, "luck for " + std::to_string(model.player_id()));
//   }
//
// Start / end / execution time are logged automatically around every handler.

#include <boxpp/service/TgBotClient.hpp>
#include <boxpp/service/HttpRoutes.hpp> // BOXPP_CONCAT, boxpp::ScopedHandlerLog

#include <boxpp/adapters/string/space_separated_string_reader.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// boxpp_tg_parse_message_sss — parse an inbound message's text into a model.
//
// This is the "parsing outside the macro" step: the inbound text is treated as
// a space-separated string and mapped onto the model's fields (in declaration
// order, taken from the validator), then validated. The business-logic handler
// only ever sees an already-parsed, already-validated model — exactly like
// boxpp_ws_parse_body does for JSON WebSocket bodies.
//
// Returns { model, nullopt } on success, or { nullptr, error } when the text
// does not parse/validate as this model (so the dispatcher can try the next).
// ---------------------------------------------------------------------------
template<typename Model, typename Validator>
inline std::pair<std::shared_ptr<Model>, std::optional<std::string>>
boxpp_tg_parse_message_sss(const std::string& text)
{
  Validator                         validator;
  boxpp::SpaceSeparatedStringReader reader(text, validator.fieldNames());
  auto [model, error] = Validator::create(reader);
  if (error)
    return { nullptr, error };
  return { model, std::nullopt };
}

// ---------------------------------------------------------------------------
// Per-service TG route type definitions and registries (commands + message)
// ---------------------------------------------------------------------------

#define BOXPP_DEFINE_TG_ROUTE_TYPES(ServiceType, CommandRegistry, MessageRegistry)                     \
  using ServiceType##_TgHandlerFn = std::function<void(ServiceType*, const boxpp::TgMessage&)>;        \
  using ServiceType##_TgMessageHandlerFn = std::function<bool(ServiceType*, const boxpp::TgMessage&)>; \
  struct ServiceType##_TgCommandRouteDef                                                               \
  {                                                                                                    \
    std::string               command;                                                                 \
    ServiceType##_TgHandlerFn handler;                                                                 \
    std::string               bot; /* resources.tgbot name */                                          \
  };                                                                                                   \
  struct ServiceType##_TgMessageRouteDef                                                               \
  {                                                                                                    \
    std::string                      label;                                                            \
    ServiceType##_TgMessageHandlerFn handler;                                                          \
    std::string                      bot; /* resources.tgbot name */                                   \
  };                                                                                                   \
  inline std::vector<ServiceType##_TgCommandRouteDef>& CommandRegistry()                               \
  {                                                                                                    \
    static std::vector<ServiceType##_TgCommandRouteDef> routes;                                        \
    return routes;                                                                                      \
  }                                                                                                    \
  inline std::vector<ServiceType##_TgMessageRouteDef>& MessageRegistry()                               \
  {                                                                                                    \
    static std::vector<ServiceType##_TgMessageRouteDef> routes;                                        \
    return routes;                                                                                      \
  }                                                                                                    \
  namespace                                                                                            \
  {                                                                                                    \
  using TgHandlerFn        = ServiceType##_TgHandlerFn;                                                 \
  using TgMessageHandlerFn = ServiceType##_TgMessageHandlerFn;                                          \
  using TgCommandRouteDef  = ServiceType##_TgCommandRouteDef;                                           \
  using TgMessageRouteDef  = ServiceType##_TgMessageRouteDef;                                           \
  }

// Set the service context for TG route registration (used in each handler .cpp)
#define BOXPP_TG_ROUTES_CONTEXT(ServiceType)                                                           \
  BOXPP_DEFINE_TG_ROUTE_TYPES(ServiceType, ServiceType##TgCommandRoutes, ServiceType##TgMessageRoutes) \
  namespace boxpp_tg_route_ctx                                                                         \
  {                                                                                                    \
  using CurrentService = ServiceType;                                                                  \
  inline auto& commandRegistry()                                                                       \
  {                                                                                                    \
    return ServiceType##TgCommandRoutes();                                                             \
  }                                                                                                    \
  inline auto& messageRegistry()                                                                       \
  {                                                                                                    \
    return ServiceType##TgMessageRoutes();                                                             \
  }                                                                                                    \
  }

// Logging flags of one bot (its TgBotSettings).
template<typename SettingsPtr> inline bool boxpp_tg_log_commands_enabled(const SettingsPtr& c) { return c && c->log_commands().value_or(false); }
template<typename SettingsPtr> inline bool boxpp_tg_log_messages_enabled(const SettingsPtr& c) { return c && c->log_messages().value_or(false); }

// The bot an endpoint belongs to — a resources.tgbot name from the service
// spec, set by the generated endpoint header (`bot:`). Inside a handler body,
// bot() is that bot: bot().sendMessage(msg.chatId, "…").
#define BOXPP_TG_CURRENT_BOT BOXPP_CONCAT(BOXPP_TG_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_TG_ENDPOINT, _BOT))

// ---------------------------------------------------------------------------
// BOXPP_BIND_REGISTERED_TG_ROUTES
// Call inside setupTgBotRoutes() to register every command and the message
// handler with the bot. Each handler is wrapped in a ScopedHandlerLog so its
// start / end / execution time are logged automatically.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_BIND_REGISTERED_TG_ROUTES(ServiceType)                                              \
  for (const auto& boxppTgCmd_ : ServiceType##TgCommandRoutes())                                  \
  {                                                                                               \
    ServiceType* boxppTgSelf_ = this;                                                             \
    getTgBot(boxppTgCmd_.bot).onCommand(                                                          \
      boxppTgCmd_.command,                                                                        \
      [boxppTgSelf_, boxppTgHandler_ = boxppTgCmd_.handler, boxppTgLabel_ = boxppTgCmd_.command,  \
       boxppTgSettings_ = getTgBotSettings(boxppTgCmd_.bot)](const boxpp::TgMessage& msg)         \
      {                                                                                           \
        boxpp::ScopedHandlerLog boxppHandlerLog_("tgbot", boxppTgLabel_);                         \
        if (boxpp_tg_log_commands_enabled(boxppTgSettings_))                                      \
          spdlog::info("[tgbot] command={} from={}", boxppTgLabel_, msg.fromUser);                \
        boxppTgHandler_(boxppTgSelf_, msg);                                                       \
      });                                                                                         \
  }                                                                                               \
  for (const auto& boxppTgMsg_ : ServiceType##TgMessageRoutes())                                  \
  {                                                                                               \
    ServiceType* boxppTgSelf_ = this;                                                             \
    getTgBot(boxppTgMsg_.bot).onMessage(                                                          \
      [boxppTgSelf_, boxppTgHandler_ = boxppTgMsg_.handler,                                       \
       boxppTgSettings_ = getTgBotSettings(boxppTgMsg_.bot)](const boxpp::TgMessage& msg) -> bool \
      {                                                                                           \
        if (boxpp_tg_log_messages_enabled(boxppTgSettings_))                                      \
          spdlog::info("[tgbot] message from={} text={}", msg.fromUser, boxpp_body_preview(msg.text)); \
        return boxppTgHandler_(boxppTgSelf_, msg);                                                \
      });                                                                                         \
  }
// clang-format on

// ---------------------------------------------------------------------------
// BOXPP_TG_COMMAND(Service) — command handler. The command string and the
// endpoint identifier come from the included endpoint header
// (BOXPP_CURRENT_TG_ENDPOINT / BOXPP_TG_ENDPOINT_<op>_COMMAND), so the spec is
// the single source of truth. The body is a member function of the service.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_TG_COMMAND_1(ServiceType)                                                        \
  BOXPP_TG_ROUTES_CONTEXT(ServiceType)                                                         \
  namespace                                                                                    \
  {                                                                                            \
  struct BOXPP_CONCAT(TgCommandHelper_, __LINE__) : boxpp_tg_route_ctx::CurrentService         \
  {                                                                                            \
    boxpp::TgBotClient& bot() { return this->getTgBot(BOXPP_TG_CURRENT_BOT); } \
    void handler(const boxpp::TgMessage& msg);                                                 \
  };                                                                                           \
  struct BOXPP_CONCAT(TgCommandReg_, __LINE__)                                                 \
  {                                                                                            \
    BOXPP_CONCAT(TgCommandReg_, __LINE__)()                                                    \
    {                                                                                          \
      boxpp_tg_route_ctx::commandRegistry().push_back(                                         \
        { BOXPP_CONCAT(BOXPP_TG_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_TG_ENDPOINT, _COMMAND)), \
          [](boxpp_tg_route_ctx::CurrentService* self, const boxpp::TgMessage& msg)            \
          {                                                                                    \
            reinterpret_cast<BOXPP_CONCAT(TgCommandHelper_, __LINE__)*>(self)->handler(msg);   \
          },                                                                                \
          BOXPP_TG_CURRENT_BOT });                                                                                \
    }                                                                                          \
  };                                                                                           \
  static BOXPP_CONCAT(TgCommandReg_, __LINE__) BOXPP_CONCAT(tgCommandRegInstance_, __LINE__);  \
  }                                                                                            \
  void BOXPP_CONCAT(TgCommandHelper_, __LINE__)::handler(const boxpp::TgMessage& msg)
// clang-format on

// BOXPP_TG_COMMAND — public macro. BOXPP_TG_COMMAND(Service) → BOXPP_TG_COMMAND_1
#define BOXPP_TG_COMMAND(...) BOXPP_TG_COMMAND_1(__VA_ARGS__)

// ---------------------------------------------------------------------------
// BOXPP_TG_MESSAGE — message handler for inbound text that did not match a
// registered command. Declared in the spec as `tgbot/message/<Model>`.
//
// Two forms:
//
//   // Typed (preferred): the inbound text is parsed + validated into <Model>
//   // OUTSIDE this body (space-separated string -> model). The body is pure
//   // business logic and receives the parsed `model` plus the raw `msg`.
//   BOXPP_TG_MESSAGE(MyService, PercentPerPlayer, msg)
//   {
//     // `model` is const PercentPerPlayer&  (already parsed + validated)
//     // `msg`   is const boxpp::TgMessage&  (msg.chatId, msg.fromUser, msg.text)
//     bot().sendMessage(msg.chatId, std::to_string(model.player_id()));
//   }
//
//   // Legacy catch-all: runs for any non-command text (no parsing).
//   BOXPP_TG_MESSAGE(MyService)
//   {
//     bot().sendMessage(msg.chatId, "You said: " + msg.text);
//   }
//
// When several typed handlers are registered, the dispatcher tries each in
// turn and the first whose model parses+validates handles the message; the
// rest are skipped. Only the matching handler logs start / end / time.
// ---------------------------------------------------------------------------

// clang-format off
#define BOXPP_TG_MESSAGE_1(ServiceType)                                                       \
  BOXPP_TG_ROUTES_CONTEXT(ServiceType)                                                         \
  namespace                                                                                    \
  {                                                                                            \
  struct BOXPP_CONCAT(TgMessageHelper_, __LINE__) : boxpp_tg_route_ctx::CurrentService         \
  {                                                                                            \
    boxpp::TgBotClient& bot() { return this->getTgBot(BOXPP_TG_CURRENT_BOT); } \
    void handler(const boxpp::TgMessage& msg);                                                 \
  };                                                                                           \
  struct BOXPP_CONCAT(TgMessageReg_, __LINE__)                                                 \
  {                                                                                            \
    BOXPP_CONCAT(TgMessageReg_, __LINE__)()                                                    \
    {                                                                                          \
      boxpp_tg_route_ctx::messageRegistry().push_back(                                         \
        { "message",                                                                           \
          [](boxpp_tg_route_ctx::CurrentService* self, const boxpp::TgMessage& msg) -> bool    \
          {                                                                                    \
            boxpp::ScopedHandlerLog boxppHandlerLog_("tgbot", "message");                      \
            reinterpret_cast<BOXPP_CONCAT(TgMessageHelper_, __LINE__)*>(self)->handler(msg);   \
            return true;                                                                       \
          },                                                                                \
          BOXPP_TG_CURRENT_BOT });                                                                                \
    }                                                                                          \
  };                                                                                           \
  static BOXPP_CONCAT(TgMessageReg_, __LINE__) BOXPP_CONCAT(tgMessageRegInstance_, __LINE__);  \
  }                                                                                            \
  void BOXPP_CONCAT(TgMessageHelper_, __LINE__)::handler(const boxpp::TgMessage& msg)
// clang-format on

// clang-format off
#define BOXPP_TG_MESSAGE_3(ServiceType, ModelType, msgVar)                                                         \
  BOXPP_TG_ROUTES_CONTEXT(ServiceType)                                                                             \
  namespace                                                                                                        \
  {                                                                                                                \
  struct BOXPP_CONCAT(TgMessageHelper_, __LINE__) : boxpp_tg_route_ctx::CurrentService                             \
  {                                                                                                                \
    boxpp::TgBotClient& bot() { return this->getTgBot(BOXPP_TG_CURRENT_BOT); } \
    void handler(const ModelType& model, const boxpp::TgMessage& msgVar);                                         \
  };                                                                                                               \
  struct BOXPP_CONCAT(TgMessageReg_, __LINE__)                                                                     \
  {                                                                                                                \
    BOXPP_CONCAT(TgMessageReg_, __LINE__)()                                                                        \
    {                                                                                                              \
      boxpp_tg_route_ctx::messageRegistry().push_back(                                                             \
        { "message/" #ModelType,                                                                                   \
          [](boxpp_tg_route_ctx::CurrentService* self, const boxpp::TgMessage& boxppTgMsg_) -> bool                \
          {                                                                                                        \
            auto [boxppModel_, boxppErr_] =                                                                        \
              boxpp_tg_parse_message_sss<ModelType, ModelType##Validator>(boxppTgMsg_.text);                       \
            if (boxppErr_ || !boxppModel_)                                                                         \
            {                                                                                                      \
              return false;                                                                                        \
            }                                                                                                      \
            boxpp::ScopedHandlerLog boxppHandlerLog_("tgbot", "message/" #ModelType);                             \
            reinterpret_cast<BOXPP_CONCAT(TgMessageHelper_, __LINE__)*>(self)->handler(*boxppModel_, boxppTgMsg_); \
            return true;                                                                                           \
          },                                                                                                    \
          BOXPP_TG_CURRENT_BOT });                                                                                                    \
    }                                                                                                              \
  };                                                                                                              \
  static BOXPP_CONCAT(TgMessageReg_, __LINE__) BOXPP_CONCAT(tgMessageRegInstance_, __LINE__);                      \
  }                                                                                                               \
  void BOXPP_CONCAT(TgMessageHelper_, __LINE__)::handler(const ModelType& model, const boxpp::TgMessage& msgVar)
// clang-format on

// BOXPP_TG_MESSAGE — variadic public macro, dispatches by argument count.
//   BOXPP_TG_MESSAGE(Service)                    -> legacy catch-all
//   BOXPP_TG_MESSAGE(Service, Model, msgVar)     -> typed, parsed outside
#define BOXPP_TG_MESSAGE_PICK(_1, _2, _3, NAME, ...) NAME
#define BOXPP_TG_MESSAGE(...) \
  BOXPP_TG_MESSAGE_PICK(__VA_ARGS__, BOXPP_TG_MESSAGE_3, BOXPP_TG_MESSAGE_2, BOXPP_TG_MESSAGE_1)(__VA_ARGS__)
