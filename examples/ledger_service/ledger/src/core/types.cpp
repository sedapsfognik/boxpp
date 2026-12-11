#include "ledger/core/types.h"

namespace ledger
{

std::string Unit::toString() const noexcept
{
  return std::to_string(ledger_api::toInt(moneyType)) + "/" + std::to_string(ledger_api::toInt(currency));
}

std::string AccountKey::toString() const noexcept
{
  const std::string s = "type=" + std::to_string(ledger_api::toInt(type)) + " owner=" + std::to_string(owner) + " unit=" + unit.toString();
  return ref.empty() ? s : s + " ref=" + ref;
}

Plan Plan::rejected(std::string why) noexcept
{
  return Plan{.reject = std::move(why)};
}

bool PostOutcome::ok() const noexcept
{
  return result == PostingResult::Posted || result == PostingResult::AlreadyPosted || result == PostingResult::NothingToPost;
}

} // namespace ledger
