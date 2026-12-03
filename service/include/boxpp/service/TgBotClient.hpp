#pragma once

#include <boxpp/service/TgText.hpp>
#include <settings/TgBotSettings.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace boxpp
{

/**
 * @brief A single inbound Telegram message (only the fields we care about).
 */
struct TgMessage
{
  std::int64_t updateId = 0;   ///< Telegram update_id
  std::int64_t chatId   = 0;   ///< Chat the message was sent in
  std::int64_t fromId   = 0;   ///< Sender user id
  std::string  fromUser;       ///< Sender @username (falls back to first_name)
  std::string  text;           ///< Raw message text
  std::string  command;        ///< Command without '/' and "@bot", lower case (e.g. "start"); empty if not a command
  std::string  args;           ///< The text after the command (trimmed); the whole text when not a command
};

/**
 * @brief Minimal Telegram Bot API client (long-polling via getUpdates).
 *
 * Uses libcurl + nlohmann_json (already project dependencies) — no extra
 * library is required. The poll loop runs on its own background thread, so
 * start() is non-blocking, mirroring WsServer / RmqClient.
 *
 * Register handlers with onCommand()/onText() BEFORE start(). Every inbound
 * message is logged. A command ("/echo hi") runs its handler; an unknown command
 * is answered with the bot's commands. Plain text runs the text handler, or is
 * answered with the bot's commands when there is none. start() publishes the
 * commands and their descriptions as the bot's menu (setMyCommands).
 * sendMessage() is thread-safe.
 */
class TgBotClient
{
public:
  using CommandCallback = std::function<void(const TgMessage&)>;
  using TextCallback    = std::function<void(const TgMessage&)>;

  explicit TgBotClient(TgBotSettings::CPtr settings);
  ~TgBotClient();

  TgBotClient(const TgBotClient&)            = delete;
  TgBotClient& operator=(const TgBotClient&) = delete;

  /**
   * @brief Register the handler of a command. A leading '/' is optional
   * ("/start" and "start" are equivalent). The description is the command's
   * text in the bot's menu. Must be called before start().
   */
  void onCommand(const std::string& command, const std::string& description, CommandCallback cb);

  /**
   * @brief Register the handler of plain text (a message that is not a
   * command). A bot has at most one. Must be called before start().
   */
  void onText(TextCallback cb);

  /// The bot's commands and their descriptions, in command order.
  TgMenu menu() const;

  /**
   * @brief Whether a handler is already registered for the given command.
   */
  bool hasCommand(const std::string& command) const;

  /**
   * @brief Verify the token (getMe) and start the long-poll loop on a
   * background thread.
   * @return true if the token is valid and polling has started.
   */
  bool start();

  /**
   * @brief Stop the poll loop and join the background thread (idempotent).
   */
  void stop();

  /**
   * @brief Send a text message to a chat. Thread-safe.
   * @return true on HTTP success with Telegram "ok": true.
   */
  bool sendMessage(std::int64_t chatId, const std::string& text);

private:
  void pollLoop();
  void dispatch(const TgMessage& msg);

  /**
   * @brief Whether a user id may use the bot. True when no allowlist is
   * configured (allowed_user_ids absent or empty — open to all), otherwise true
   * only if the id is in the allowlist.
   */
  bool isAuthorized(std::int64_t userId) const;

  // Low-level Bot API calls; return the raw response body ("" on error).
  std::string apiGet(const std::string& method, const std::string& query, long timeoutMs);
  std::string apiPost(const std::string& method, const std::string& jsonBody, long timeoutMs);

  TgBotSettings::CPtr settings_;
  std::string         apiBase_;      ///< https://api.telegram.org/bot<token>
  std::atomic<bool>   running_{ false };
  std::thread         pollThread_;
  std::int64_t        offset_ = 0;   ///< next getUpdates offset (ack cursor)

  void publishMenu();

  struct Command
  {
    std::string     description;
    CommandCallback handler;
  };

  mutable std::mutex             mutex_;
  std::map<std::string, Command> commands_;
  TextCallback                   textHandler_;
  std::string                    username_; ///< the bot's @username (getMe), for "/cmd@bot"
};

} // namespace boxpp
