#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <mutex>

#include <boxpp/service/TgBotClient.hpp>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

// Accumulate the response body.
std::size_t tgWriteCb(char* ptr, std::size_t size, std::size_t nmemb, void* userdata)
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
void ensureCurlGlobalInit()
{
  static std::once_flag flag;
  std::call_once(flag,
                 []()
                 {
                   curl_global_init(CURL_GLOBAL_DEFAULT);
                 });
}

} // namespace

TgBotClient::TgBotClient(TgBotSettings::CPtr settings) : settings_(std::move(settings)), apiBase_("https://api.telegram.org/bot" + settings_->token())
{
}

TgBotClient::~TgBotClient()
{
  stop();
}

namespace
{

// Commands are keyed without the leading '/', lower case. Accept either form from callers.
std::string normalizeCommand(const std::string& command)
{
  return detail::tgLower(!command.empty() && command.front() == '/' ? command.substr(1) : command);
}

} // namespace

void TgBotClient::onCommand(const std::string& command, const std::string& description, CommandCallback cb)
{
  const std::lock_guard<std::mutex> lock(mutex_);
  commands_[normalizeCommand(command)] = Command{description, std::move(cb)};
}

void TgBotClient::onText(TextCallback cb)
{
  const std::lock_guard<std::mutex> lock(mutex_);
  textHandler_ = std::move(cb);
}

bool TgBotClient::hasCommand(const std::string& command) const
{
  const std::lock_guard<std::mutex> lock(mutex_);
  return commands_.find(normalizeCommand(command)) != commands_.end();
}

TgMenu TgBotClient::menu() const
{
  const std::lock_guard<std::mutex> lock(mutex_);
  TgMenu out;
  for (const auto& [command, c] : commands_)
  {
    out.emplace_back(command, c.description.empty() ? command : c.description);
  }
  return out;
}

void TgBotClient::publishMenu()
{
  nlohmann::json commands = nlohmann::json::array();
  for (const auto& [command, description] : menu())
  {
    commands.push_back({{"command", command}, {"description", description}});
  }
  const std::string resp = apiPost("setMyCommands", nlohmann::json{{"commands", commands}}.dump(), 10000);
  const auto j           = nlohmann::json::parse(resp, nullptr, /*allow_exceptions=*/false);
  if (j.is_object() && j.value("ok", false))
  {
    spdlog::info("[tgbot] @{} menu: {} command(s)", username_, commands.size());
  }
  else
  {
    spdlog::warn("[tgbot] @{} setMyCommands failed: {}", username_, resp);
  }
}

bool TgBotClient::start()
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
  const auto j = nlohmann::json::parse(me, nullptr, /*allow_exceptions=*/false);
  if (!j.is_object())
  {
    running_ = false;
    spdlog::error("[tgbot] getMe answered something that is not a JSON object");
    return false;
  }
  // value() still throws on a field of the wrong type: the answer is Telegram's, caught here.
  try
  {
    if (!j.value("ok", false) || !j.contains("result"))
    {
      running_ = false;
      spdlog::error("[tgbot] getMe rejected by Telegram: {}", me);
      return false;
    }
    const auto& result = j["result"];
    username_          = result.value("username", std::string{});
    spdlog::info("[tgbot] connected as @{} (id={})", username_, result.value("id", static_cast<std::int64_t>(0)));
  }
  catch (const std::exception& e)
  {
    running_ = false;
    spdlog::error("[tgbot] getMe answer unreadable: {}", e.what());
    return false;
  }

  publishMenu();
  pollThread_ = std::thread(
    [this]()
    {
      pollLoop();
    });
  return true;
}

void TgBotClient::stop()
{
  running_ = false; // the xfer-progress callback aborts any in-flight getUpdates
  if (pollThread_.joinable())
  {
    pollThread_.join();
  }
}

void TgBotClient::pollLoop()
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

    const auto j = nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false);
    if (!j.is_object())
    {
      spdlog::warn("[tgbot] getUpdates answered something that is not a JSON object");
      std::this_thread::sleep_for(std::chrono::seconds(1));
      continue;
    }
    // value() still throws on a field of the wrong type: the answer is Telegram's, caught here.
    try
    {
      if (!j.value("ok", false) || !j.contains("result") || !j["result"].is_array())
      {
        spdlog::warn("[tgbot] getUpdates returned a non-ok payload: {}", body);
        std::this_thread::sleep_for(std::chrono::seconds(1));
        continue;
      }

      for (const auto& upd : j["result"])
      {
        const std::int64_t updateId = upd.value("update_id", static_cast<std::int64_t>(0));
        offset_                     = updateId + 1; // acknowledge by advancing the cursor

        if (!upd.contains("message"))
        {
          continue; // ignore edited messages, callbacks, etc. for now
        }
        const auto& m = upd["message"];

        const std::string text = m.value("text", std::string{});
        const TgText parsed    = parseTgText(text);
        if (tgForAnotherBot(parsed, username_))
        {
          continue; // "/cmd@other_bot" in a group: not ours to answer
        }
        const bool hasFrom = m.contains("from");
        const TgMessage msg{
          .updateId = updateId,
          .chatId   = m.contains("chat") ? m["chat"].value("id", static_cast<std::int64_t>(0)) : std::int64_t{0},
          .fromId   = hasFrom ? m["from"].value("id", static_cast<std::int64_t>(0)) : std::int64_t{0},
          .fromUser = hasFrom ? m["from"].value("username", m["from"].value("first_name", std::string{})) : std::string{},
          .text     = text,
          .command  = parsed.command,
          .args     = parsed.args,
        };

        dispatch(msg);
      }
    }
    catch (const std::exception& e)
    {
      spdlog::warn("[tgbot] getUpdates answer unreadable: {}", e.what());
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
  }

  spdlog::info("[tgbot] long-polling stopped");
}

bool TgBotClient::isAuthorized(const std::int64_t userId) const
{
  const auto& allow = settings_->allowed_user_ids();
  // No allowlist configured (absent or empty) => the bot is open to everyone.
  if (!allow.has_value() || allow->empty())
  {
    return true;
  }
  return std::find(allow->begin(), allow->end(), userId) != allow->end();
}

void TgBotClient::dispatch(const TgMessage& msg)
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

bool TgBotClient::sendMessage(const std::int64_t chatId, const std::string& text)
{
  const nlohmann::json body = {{"chat_id", chatId}, {"text", text}};

  // Retry transient Telegram/network failures a few times.
  for (std::int32_t attempt = 1; attempt <= 3; ++attempt)
  {
    const std::string resp = apiPost("sendMessage", body.dump(), 10000);
    if (resp.empty())
    {
      spdlog::warn("[tgbot] sendMessage failed (empty response), attempt {}/3, chat={}", attempt, chatId);
      continue;
    }

    const auto j = nlohmann::json::parse(resp, nullptr, /*allow_exceptions=*/false);
    if (!j.is_object())
    {
      spdlog::warn("[tgbot] sendMessage answered something that is not a JSON object, attempt {}/3, chat={}, response={}", attempt, chatId, resp);
      continue;
    }
    const auto ok = j.find("ok");
    if (ok != j.end() && ok->is_boolean() && ok->get<bool>())
    {
      return true;
    }
    spdlog::warn("[tgbot] sendMessage rejected by Telegram, attempt {}/3, chat={}, response={}", attempt, chatId, resp);
  }

  return false;
}

std::string TgBotClient::apiGet(const std::string& method, const std::string& query, const std::int64_t timeoutMs)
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

std::string TgBotClient::apiPost(const std::string& method, const std::string& jsonBody, const std::int64_t timeoutMs)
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
