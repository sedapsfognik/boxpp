#include "support/LedgerAnswers.hpp"

#include "AccountBalanceValidator.hpp"
#include "ledger/core/StableText.hpp"

#include <boxpp/CheckedAccess.hpp>
#include <gtest/gtest.h>

namespace ledger::test
{

std::optional<Amount> balanceAfter(const PostingOutcome& outcome, const Account& account) noexcept
{
  for (const AccountBalance& balance : outcome.balances())
  {
    if (AccountBalanceValidator::toAccount(balance) == account)
    {
      return balance.balance().value();
    }
  }
  ADD_FAILURE() << "the posting left no balance on " << stableText(account);
  return std::nullopt;
}

std::string refusalWords(const PostingOutcome& outcome) noexcept
{
  return outcome.error() ? outcome.error()->value() : std::string();
}

std::optional<AccountStatus> statusOf(const std::optional<AccountData>& account) noexcept
{
  return account ? std::optional<AccountStatus>(account->status_id()) : std::nullopt;
}

std::string firstError(const Catalog& catalog) noexcept
{
  const std::string* const error = boxpp::firstOf(catalog.errors());
  return error ? *error : std::string();
}

std::string findingsText(const ReconcileReport& report) noexcept
{
  std::string lines;
  for (const Violation& violation : report.violations())
  {
    lines += violation.invariant().value() + " #" + std::to_string(violation.subject()) + ": " + violation.message().value() + "\n";
  }
  return report.error() ? lines + "stopped: " + report.error()->value() + "\n" : lines;
}

} // namespace ledger::test
