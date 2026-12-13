#include "ledger/core/Types.hpp"

#include "PlanValidator.hpp"
#include "StorageFailureValidator.hpp"
#include "ledger/core/Errors.hpp"

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

namespace
{
// The longest Refusal and Message (protocol/spec/types).
constexpr std::uint64_t kMaxRefusal = 1024;
constexpr std::uint64_t kMaxMessage = 65536;

// A UTF-8 continuation byte (10xxxxxx): never the first byte of a character.
bool continuesCharacter(const char c) noexcept
{
  return (static_cast<std::uint8_t>(c) & 0xC0) == 0x80;
}
} // namespace

std::string cut(const std::string& words, const std::uint64_t maxBytes) noexcept
{
  if (words.empty())
  {
    return "-";
  }
  if (words.size() <= maxBytes)
  {
    return words;
  }
  std::uint64_t end = maxBytes;
  while (end > 0 && continuesCharacter(boxpp::charAt(words, end)))
  {
    --end;
  }
  return end == 0 ? std::string(boxpp::slice(words, 0, maxBytes)) : std::string(boxpp::slice(words, 0, end));
}

Refusal refusal(const std::string& why) noexcept
{
  const auto made = Refusal::create(cut(why, kMaxRefusal));
  if (!made.value)
  {
    boxpp::fatal("a refusal cut to its type: " + made.error.value_or("invalid"));
  }
  return *made.value;
}

Message message(const std::string& words) noexcept
{
  const auto made = Message::create(cut(words, kMaxMessage));
  if (!made.value)
  {
    boxpp::fatal("a message cut to its type: " + made.error.value_or("invalid"));
  }
  return *made.value;
}

StorageFailure storageFailure(const StorageFault fault, const std::string& words) noexcept
{
  return certain(StorageFailureValidator::create({
                   .fault   = fault,
                   .message = message(words.empty() ? std::string("storage failure") : words),
                 }),
                 "storage failure");
}

std::string toText(const MoneyConfig& moneyConfig) noexcept
{
  return std::to_string(ledger_api::toInt(moneyConfig.money_type_id())) + "/" + std::to_string(ledger_api::toInt(moneyConfig.currency_id()));
}

std::string toText(const Account& account) noexcept
{
  // "unit=" is the money config. The word stays: this text is part of stored idempotency keys.
  const std::string s = "type=" + std::to_string(ledger_api::toInt(account.type_id())) + " owner=" + std::to_string(account.owner_id().value()) +
                        " unit=" + std::to_string(ledger_api::toInt(account.money_type_id())) + "/" + std::to_string(ledger_api::toInt(account.currency_id()));
  return account.ref().value().empty() ? s : s + " ref=" + account.ref().value();
}

Plan rejected(const std::string& why) noexcept
{
  return certain(PlanValidator::create({.reject = refusal(why)}), "a rejecting plan");
}

Plan planned(std::vector<TransferLine> transfers, std::vector<Account> closeAfter) noexcept
{
  return certain(PlanValidator::create({
                   .transfers   = std::move(transfers),
                   .close_after = std::move(closeAfter),
                 }),
                 "a plan");
}

bool posted(const PostingOutcome& outcome) noexcept
{
  return outcome.result() == PostingResult::Posted || outcome.result() == PostingResult::AlreadyPosted || outcome.result() == PostingResult::NothingToPost;
}

} // namespace ledger
