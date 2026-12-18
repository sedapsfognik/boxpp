#include "support/LedgerAnswers.hpp"

#include "AccountBalanceValidator.hpp"

#include <boxpp/CheckedAccess.hpp>
#include <gtest/gtest.h>

namespace ledger::test
{

std::optional<Cents> balanceAfter(const PostingOutcome& outcome, const Account& account) noexcept
{
  for (const AccountBalance& balance : outcome.balances())
  {
    if (AccountBalanceValidator::toAccount(balance) == account)
    {
      return balance.balance();
    }
  }

  ADD_FAILURE() << "the posting left no balance on " << account.toJson();
  return std::nullopt;
}

std::string refusalWords(const PostingOutcome& outcome) noexcept
{
  return outcome.error() ? outcome.error()->value() : std::string();
}

std::optional<AccountStatus> getStatusOf(const std::optional<AccountData>& account) noexcept
{
  return account ? std::optional<AccountStatus>(account->status_id()) : std::nullopt;
}

std::string firstError(const Catalog& catalog) noexcept
{
  const std::string* const error = boxpp::firstOf(catalog.getErrors());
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
