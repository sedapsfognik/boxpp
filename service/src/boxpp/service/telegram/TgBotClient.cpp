#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <mutex>
#include <optional>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/model/JsonText.hpp>
#include <boxpp/service/LogPreview.hpp>
#include <boxpp/service/telegram/TgBotClient.hpp>
#include <boxpp/service/telegram/TgReplies.hpp>
#include <boxpp/service/telegram/TgText.hpp>
#include <boxpp/service/telegram/TgTextParsing.hpp>
#include <curl/curl.h>
#include <spdlog/spdlog.h>
#include <telegram/TelegramAnswerValidator.hpp>
#include <telegram/TelegramBotCommandValidator.hpp>
#include <telegram/TelegramMeValidator.hpp>
#include <telegram/TelegramSendMessageValidator.hpp>
#include <telegram/TelegramSetMyCommandsValidator.hpp>
#include <telegram/TelegramUpdatesValidator.hpp>

namespace boxpp
{

namespace
{

// libcurl's write callback: appends the received bytes to the response body (response).
std::size_t appendToResponse(char* data, std::size_t size, std::size_t count, void* response) noexcept
{
  static_cast<std::string*>(response)->append(data, size * count);
  return size * count;
}

// libcurl's progress callback: returning non-zero aborts the in-flight transfer, which is
// how a blocking long-poll is interrupted promptly on shutdown. clientp points at
// the client's running_ flag.
extern "C" int abortWhenStopped(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
  auto* const running = static_cast<std::atomic<bool>*>(clientp);
  return (running && running->load()) ? 0 : 1;
}

// Initialise libcurl exactly once for the whole process.
void ensureCurlGlobalInit() noexcept
{
  static std::once_flag flag;
  std::call_once(flag,
                 []()
                 {
                   curl_global_init(CURL_GLOBAL_DEFAULT);
                 });
}

// Everything the client sends to and reads from the Bot API is a model of
// service/telegram/*.yaml, built and read through its generated validator.

// The JSON text of a request model.
template<typename Validator, typename Model>
WriteResult<std::string> requestJson(const Model& model) noexcept
{
  return writeJsonText(
    [&model](DataWriter& writer)
    {
      return Validator::write(model, writer);
    });
}

// Why an answer is not a success: Telegram's own description, or why the answer
// is not one (a preview of it, never the whole body).
std::string whyNot(const std::optional<std::string>& description, const std::optional<std::string>& error, const std::string& answer) noexcept
{
  if (error)
  {
    return "unreadable answer (" + *error + "): " + bodyPreview(answer, 512);
  }

  return description.value_or("no description");
}

template<typename Model>
std::optional<std::string> descriptionOf(const std::shared_ptr<Model>& answer) noexcept
{
  return answer ? answer->description() : std::nullopt;
}

} // namespace

TgBotClient::TgBotClient(TgBotSettings::CPtr settings) noexcept : settings_(std::move(settings)), apiBase_("https://api.telegram.org/bot" + settings_->token())
{
}

TgBotClient::~TgBotClient() noexcept
{
  stop();
}

void TgBotClient::onCommand(const std::string& command, const std::string& description, CommandCallback handler) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  commands_.insert_or_assign(tgCommandKey(command), Command{description, std::move(handler)});
}

void TgBotClient::onText(TextCallback handler) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  textHandler_ = std::move(handler);
}

bool TgBotClient::hasCommand(const std::string& command) const noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  return commands_.find(tgCommandKey(command)) != commands_.end();
}

TgMenu TgBotClient::menu() const noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  TgMenu commands;
  for (const auto& [command, registered] : commands_)
  {
    commands.emplace_back(command, registered.description.empty() ? command : registered.description);
  }

  return commands;
}

void TgBotClient::publishMenu() noexcept
{
  std::vector<TelegramBotCommand> commands;
  for (const auto& [command, description] : menu())
  {
    const auto [entry, error] = TelegramBotCommandValidator::create(command, description);
    if (!entry)
    {
      spdlog::warn("[tgbot] @{} menu not published: /{}: {}", username_, command, error.value_or(""));
      return;
    }

    commands.push_back(*entry);
  }

  const auto [request, requestError] = TelegramSetMyCommandsValidator::create(commands);

  const WriteResult<std::string> body =
    request ? requestJson<TelegramSetMyCommandsValidator>(*request) : WriteResult<std::string>{requestError, std::nullopt, std::nullopt};

  if (!body.data)
  {
    spdlog::warn("[tgbot] @{} menu not published: {}", username_, body.error.value_or(""));
    return;
  }

  const std::string answerText = apiPost("setMyCommands", *body.data, 10000);
  const auto [answer, error]   = TelegramAnswerValidator::create<NlohmannJsonReader>(answerText);
  if (answer && answer->ok())
  {
    spdlog::info("[tgbot] @{} menu: {} command(s)", username_, commands.size());
  }
  else
  {
    spdlog::warn("[tgbot] @{} setMyCommands failed: {}", username_, whyNot(descriptionOf(answer), error, answerText));
  }
}

bool TgBotClient::start() noexcept
{
  ensureCurlGlobalInit();

  // Mark running BEFORE the first request: the transfer-abort progress callback
  // used by apiGet() cancels the transfer whenever running_ is false, so getMe()
  // must run with the flag already set (otherwise it is aborted immediately).
  running_ = true;

  // Verify the token and learn who we are.
  const std::string me = apiGet("getMe", "", 10000);
  if (me.empty())
  {
    running_ = false;
    spdlog::error("[tgbot] getMe failed — check network access to api.telegram.org and the bot token");
    return false;
  }

  const auto [answer, error] = TelegramMeValidator::create<NlohmannJsonReader>(me);
  if (!answer || !answer->ok() || !answer->result())
  {
    running_ = false;
    spdlog::error("[tgbot] getMe failed: {}", whyNot(descriptionOf(answer), error, me));
    return false;
  }

  const TelegramUser& result = *answer->result();
  username_                  = result.username().value_or(std::string{});
  spdlog::info("[tgbot] connected as @{} (id={})", username_, result.id());

  publishMenu();

  pollThread_ = std::thread(
    [this]()
    {
      pollLoop();
    });

  return true;
}

void TgBotClient::stop() noexcept
{
  running_ = false; // the xfer-progress callback aborts any in-flight getUpdates
  if (pollThread_.joinable())
  {
    pollThread_.join();
  }
}

void TgBotClient::pollLoop() noexcept
{
  const std::int64_t pollSeconds = static_cast<std::int64_t>(settings_->pollingTimeout());
  // The curl transfer timeout must exceed the server-side long-poll timeout.
  const std::int64_t curlTimeoutMs = (pollSeconds + 10) * 1000;

  spdlog::info("[tgbot] long-polling started (timeout={}s)", pollSeconds);

  while (running_)
  {
    const std::string query = "timeout=" + std::to_string(pollSeconds) + (offset_ != 0 ? "&offset=" + std::to_string(offset_) : std::string());

    const std::string body = apiGet("getUpdates", query, curlTimeoutMs);
    if (!running_)
    {
      break;
    }

    if (body.empty())
    {
      // Idle long-poll timeout, abort, or transient error — just poll again.
      continue;
    }

    const auto [answer, error] = TelegramUpdatesValidator::create<NlohmannJsonReader>(body);
    if (!answer || !answer->ok() || !answer->result())
    {
      spdlog::warn("[tgbot] getUpdates failed: {}", whyNot(descriptionOf(answer), error, body));
      std::this_thread::sleep_for(std::chrono::seconds(1));
      continue;
    }

    for (const TelegramUpdate& update : *answer->result())
    {
      offset_ = update.updateId() + 1; // acknowledge by advancing the cursor

      const std::optional<TelegramMessage>& message = update.message();
      if (!message)
      {
        continue; // ignore edited messages, callbacks, etc. for now
      }

      const std::string text = message->text().value_or(std::string{});
      const TgText parsed    = parseTgText(text);
      if (tgForAnotherBot(parsed, username_))
      {
        continue; // "/cmd@other_bot" in a group: not ours to answer
      }

      const std::optional<TelegramUser>& from = message->from();
      const TgMessage msg{
        .updateId = update.updateId(),
        .chatId   = message->chat().id(),
        .fromId   = from ? from->id() : std::int64_t{0},
        .fromUser = from ? from->username().value_or(from->firstName().value_or(std::string{})) : std::string{},
        .text     = text,
        .command  = parsed.command,
        .args     = parsed.args,
      };

      dispatch(msg);
    }
  }

  spdlog::info("[tgbot] long-polling stopped");
}

bool TgBotClient::isAuthorized(const std::int64_t userId) const noexcept
{
  const std::optional<std::vector<std::int64_t>>& allowedUserIds = settings_->allowedUserIds();
  // No allowlist configured (absent or empty) => the bot is open to everyone.
  if (!allowedUserIds.has_value() || allowedUserIds->empty())
  {
    return true;
  }

  return std::find(allowedUserIds->begin(), allowedUserIds->end(), userId) != allowedUserIds->end();
}

void TgBotClient::dispatch(const TgMessage& msg) noexcept
{
  // Every inbound message is logged.
  spdlog::info("[tgbot] message from @{} (id={}, chat={}): '{}'", msg.fromUser, msg.fromId, msg.chatId, msg.text);

  // Enforce the allowlist before any handler runs: an unauthorized sender is
  // logged, told once, and otherwise ignored.
  if (!isAuthorized(msg.fromId))
  {
    spdlog::warn("[tgbot] denied unauthorized user @{} (id={})", msg.fromUser, msg.fromId);
    sendMessage(msg.chatId, "\xE2\x9B\x94 You are not authorized to use this bot.");
    return;
  }

  // A command runs its handler; plain text runs the text handler. Without one,
  // the reply lists the bot's commands.
  const CommandCallback handler = handlerOf(msg);

  if (handler)
  {
    handler(msg);
  }
  else if (!msg.command.empty())
  {
    spdlog::info("[tgbot] @{}: unknown command /{}", username_, msg.command);
    sendMessage(msg.chatId, tgUnknownCommandReply(msg.command, menu()));
  }
  else
  {
    sendMessage(msg.chatId, tgNotACommandReply(menu()));
  }
}

TgBotClient::CommandCallback TgBotClient::handlerOf(const TgMessage& msg) const noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  if (msg.command.empty())
  {
    return textHandler_;
  }

  const auto command = commands_.find(msg.command);
  if (command == commands_.end())
  {
    return nullptr;
  }

  return command->second.handler;
}

bool TgBotClient::sendMessage(const std::int64_t chatId, const std::string& text) noexcept
{
  const auto [request, requestError] = TelegramSendMessageValidator::create(chatId, text);

  const WriteResult<std::string> body =
    request ? requestJson<TelegramSendMessageValidator>(*request) : WriteResult<std::string>{requestError, std::nullopt, std::nullopt};

  if (!body.data)
  {
    spdlog::warn("[tgbot] sendMessage not sent, chat={}: {}", chatId, body.error.value_or(""));
    return false;
  }

  // Retry transient Telegram/network failures a few times.
  for (std::int32_t attempt = 1; attempt <= 3; ++attempt)
  {
    const std::string answerText = apiPost("sendMessage", *body.data, 10000);
    if (answerText.empty())
    {
      spdlog::warn("[tgbot] sendMessage failed (empty response), attempt {}/3, chat={}", attempt, chatId);
      continue;
    }

    const auto [answer, error] = TelegramAnswerValidator::create<NlohmannJsonReader>(answerText);
    if (answer && answer->ok())
    {
      return true;
    }

    spdlog::warn("[tgbot] sendMessage failed, attempt {}/3, chat={}: {}", attempt, chatId, whyNot(descriptionOf(answer), error, answerText));
  }

  return false;
}

std::string TgBotClient::apiGet(const std::string& method, const std::string& query, const std::int64_t timeoutMs) noexcept
{
  CURL* const curl = curl_easy_init();
  if (!curl)
  {
    return {};
  }

  const std::string url = apiBase_ + "/" + method + (query.empty() ? std::string() : "?" + query);

  std::string response;
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &appendToResponse);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeoutMs));
  // Allow prompt interruption on shutdown via the progress callback.
  curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &abortWhenStopped);
  curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &running_);

  const CURLcode result = curl_easy_perform(curl);
  curl_easy_cleanup(curl);

  if (result != CURLE_OK)
  {
    // Aborted on shutdown or an idle long-poll timeout are both expected.
    if (result != CURLE_ABORTED_BY_CALLBACK && result != CURLE_OPERATION_TIMEDOUT)
    {
      spdlog::warn("[tgbot] {} request failed: {}", method, curl_easy_strerror(result));
    }

    return {};
  }

  return response;
}

std::string TgBotClient::apiPost(const std::string& method, const std::string& jsonBody, const std::int64_t timeoutMs) noexcept
{
  CURL* const curl = curl_easy_init();
  if (!curl)
  {
    return {};
  }

  const std::string url = apiBase_ + "/" + method;
  std::string response;

  curl_slist* const headers = curl_slist_append(nullptr, "content-type: application/json");

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_POST, 1L);
  curl_easy_setopt(curl, CURLOPT_POSTFIELDS, jsonBody.c_str());
  curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(jsonBody.size()));
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &appendToResponse);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeoutMs));

  const CURLcode result = curl_easy_perform(curl);
  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);

  if (result != CURLE_OK)
  {
    spdlog::warn("[tgbot] {} request failed: {}", method, curl_easy_strerror(result));
    return {};
  }

  return response;
}

} // namespace boxpp
