#include "ledger/core/types.h"

namespace ledger
{

std::string Unit::toString() const
{
  return std::to_string(moneyType) + "/" + std::to_string(currency);
}

std::string AccountKey::toString() const
{
  std::string s = "type=" + std::to_string(type) + " owner=" + std::to_string(owner) + " unit=" + unit.toString();
  if (!ref.empty())
    s += " ref=" + ref;
  return s;
}

const char* toString(PostResult r)
{
  switch (r)
  {
    case PostResult::Posted:
      return "Posted";
    case PostResult::AlreadyPosted:
      return "AlreadyPosted";
    case PostResult::InsufficientFunds:
      return "InsufficientFunds";
    case PostResult::AccountClosed:
      return "AccountClosed";
    case PostResult::PreconditionFailed:
      return "PreconditionFailed";
    case PostResult::IdempotencyConflict:
      return "IdempotencyConflict";
    case PostResult::Invalid:
      return "Invalid";
    case PostResult::Unavailable:
      return "Unavailable";
    case PostResult::NothingToPost:
      return "NothingToPost";
  }
  return "Unknown";
}

Plan Plan::rejected(std::string why)
{
  Plan p;
  p.reject = std::move(why);
  return p;
}

bool PostOutcome::ok() const
{
  return result == PostResult::Posted || result == PostResult::AlreadyPosted || result == PostResult::NothingToPost;
}

} // namespace ledger
