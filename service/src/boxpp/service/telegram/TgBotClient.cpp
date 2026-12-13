#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <mutex>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/model/NestedJson.hpp>
#include <boxpp/service/LogPreview.hpp>
#include <boxpp/service/telegram/TgBotClient.hpp>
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

// Accumulate the response body.
std::size_t tgWriteCb(char* ptr, std::size_t size, std::size_t nmemb, void* userdata) noexcept
{
  static_cast<std::string*>(userdata)->append(ptr, size * nmemb);
  return size * nmemb;
}

// Progress callback: returning non-zero aborts the in-flight transfer, which is
// how we interrupt a blocking long-poll promptly on shutdown. clientp points at
// the client's running_ flag.
extern "C" int tgXferInfo(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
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

} // namespace

TgBotClient::TgBotClient(TgBotSettings::CPtr settings) noexcept : settings_(std::move(settings)), apiBase_("https://api.telegram.org/bot" + settings_->token())
{
}

TgBotClient::~TgBotClient() noexcept
{
  stop();
}

namespace
{

// Commands are keyed without the leading '/', lower case. Accept either form from callers.
std::string normalizeCommand(const std::string& command) noexcept
{
  return detail::tgLower(std::string(charAt(command, 0) == '/' ? slice(command, 1) : std::string_view(command)));
}

} // namespace

void TgBotClient::onCommand(const std::string& command, const std::string& description, CommandCallback cb) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  commands_.insert_or_assign(normalizeCommand(command), Command{description, std::move(cb)});
}

void TgBotClient::onText(TextCallback cb) noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  textHandler_ = std::move(cb);
}

bool TgBotClient::hasCommand(const std::string& command) const noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  return commands_.find(normalizeCommand(command)) != commands_.end();
}

namespace
{
// Everything the client sends to and reads from the Bot API is a model of
// service/telegram/*.yaml, built and read through its generated validator.

// The JSON text of a request model.
template<typename Validator, typename Model>
boxpp::WriteResult<std::string> requestJson(const Model& model) noexcept
{
  return boxpp::writeNestedJson(
    [&model](boxpp::IDataWriter& writer)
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
    return "unreadable answer (" + *error + "): " + boxpp::bodyPreview(answer, 512);
  }
  return description.value_or("no description");
}

template<typename Model>
std::optional<std::string> descriptionOf(const std::shared_ptr<Model>& answer) noexcept
{
  return answer ? answer->description() : std::nullopt;
}
} // namespace

TgMenu TgBotClient::menu() const noexcept
{
  const std::lock_guard<std::mutex> lock(mutex_);
  TgMenu out;
  for (const auto& [command, c] : commands_)
  {
    out.emplace_back(command, c.description.empty() ? command : c.description);
  }
  return out;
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
  const auto body = request ? requestJson<TelegramSetMyCommandsValidator>(*request) : boxpp::WriteResult<std::string>{requestError, std::nullopt, std::nullopt};
  if (!body.data)
  {
    spdlog::warn("[tgbot] @{} menu not published: {}", username_, body.error.value_or(""));
    return;
  }
  const std::string resp     = apiPost("setMyCommands", *body.data, 10000);
  const auto [answer, error] = TelegramAnswerValidator::create<boxpp::NlohmannJsonReader>(resp);
  if (answer && answer->ok())
  {
    spdlog::info("[tgbot] @{} menu: {} command(s)", username_, commands.size());
  }
  else
  {
    spdlog::warn("[tgbot] @{} setMyCommands failed: {}", username_, whyNot(descriptionOf(answer), error, resp));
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
  const auto [answer, error] = TelegramMeValidator::create<boxpp::NlohmannJsonReader>(me);
  if (!answer || !answer->ok() || !answer->result())
  {
    running_ = false;
    spdlog::error("[tgbot] getMe failed: {}", whyNot(descriptionOf(answer), error, me));
    return false;
  }
  const TelegramUser& bot = *answer->result();
  username_               = bot.username().value_or(std::string{});
  spdlog::info("[tgbot] connected as @{} (id={})", username_, bot.id());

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
  const std::int64_t pollSeconds = static_cast<std::int64_t>(settings_->polling_timeout());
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

    const auto [answer, error] = TelegramUpdatesValidator::create<boxpp::NlohmannJsonReader>(body);
    if (!answer || !answer->ok() || !answer->result())
    {
      spdlog::warn("[tgbot] getUpdates failed: {}", whyNot(descriptionOf(answer), error, body));
      std::this_thread::sleep_for(std::chrono::seconds(1));
      continue;
    }

    for (const auto& update : *answer->result())
    {
      offset_ = update.update_id() + 1; // acknowledge by advancing the cursor

      const auto& message = update.message();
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
      const auto& from = message->from();
      const TgMessage msg{
        .updateId = update.update_id(),
        .chatId   = message->chat().id(),
        .fromId   = from ? from->id() : std::int64_t{0},
        .fromUser = from ? from->username().value_or(from->first_name().value_or(std::string{})) : std::string{},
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
  const auto& allow = settings_->allowed_user_ids();
  // No allowlist configured (absent or empty) => the bot is open to everyone.
  if (!allow.has_value() || allow->empty())
  {
    return true;
  }
  return std::find(allow->begin(), allow->end(), userId) != allow->end();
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
  const std::function<void(const TgMessage&)> handler = [&]() -> std::function<void(const TgMessage&)>
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (msg.command.empty())
    {
      return textHandler_;
    }
    const auto it = commands_.find(msg.command);
    if (it == commands_.end())
    {
      return nullptr;
    }
    return it->second.handler;
  }();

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

bool TgBotClient::sendMessage(const std::int64_t chatId, const std::string& text) noexcept
{
  const auto [request, requestError] = TelegramSendMessageValidator::create(chatId, text);
  const auto body = request ? requestJson<TelegramSendMessageValidator>(*request) : boxpp::WriteResult<std::string>{requestError, std::nullopt, std::nullopt};
  if (!body.data)
  {
    spdlog::warn("[tgbot] sendMessage not sent, chat={}: {}", chatId, body.error.value_or(""));
    return false;
  }

  // Retry transient Telegram/network failures a few times.
  for (std::int32_t attempt = 1; attempt <= 3; ++attempt)
  {
    const std::string resp = apiPost("sendMessage", *body.data, 10000);
    if (resp.empty())
    {
      spdlog::warn("[tgbot] sendMessage failed (empty response), attempt {}/3, chat={}", attempt, chatId);
      continue;
    }
    const auto [answer, error] = TelegramAnswerValidator::create<boxpp::NlohmannJsonReader>(resp);
    if (answer && answer->ok())
    {
      return true;
    }
    spdlog::warn("[tgbot] sendMessage failed, attempt {}/3, chat={}: {}", attempt, chatId, whyNot(descriptionOf(answer), error, resp));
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

  std::string resp;
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &tgWriteCb);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeoutMs));
  // Allow prompt interruption on shutdown via the progress callback.
  curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &tgXferInfo);
  curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &running_);

  const CURLcode rc = curl_easy_perform(curl);
  curl_easy_cleanup(curl);

  if (rc != CURLE_OK)
  {
    // Aborted on shutdown or an idle long-poll timeout are both expected.
    if (rc != CURLE_ABORTED_BY_CALLBACK && rc != CURLE_OPERATION_TIMEDOUT)
    {
      spdlog::warn("[tgbot] {} request failed: {}", method, curl_easy_strerror(rc));
    }
    return {};
  }
  return resp;
}

std::string TgBotClient::apiPost(const std::string& method, const std::string& jsonBody, const std::int64_t timeoutMs) noexcept
{
  CURL* const curl = curl_easy_init();
  if (!curl)
  {
    return {};
  }

  const std::string url = apiBase_ + "/" + method;
  std::string resp;

  curl_slist* const headers = curl_slist_append(nullptr, "Content-Type: application/json");

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_POST, 1L);
  curl_easy_setopt(curl, CURLOPT_POSTFIELDS, jsonBody.c_str());
  curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(jsonBody.size()));
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &tgWriteCb);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeoutMs));

  const CURLcode rc = curl_easy_perform(curl);
  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);

  if (rc != CURLE_OK)
  {
    spdlog::warn("[tgbot] {} request failed: {}", method, curl_easy_strerror(rc));
    return {};
  }
  return resp;
}

} // namespace boxpp
