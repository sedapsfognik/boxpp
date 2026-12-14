#pragma once

// What the ledger answered, as the tests check it and print it in a failure message.

#include "Account.hpp"
#include "AccountData.hpp"
#include "PostingOutcome.hpp"
#include "ReconcileReport.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <optional>
#include <string>

namespace ledger::test
{

// The balance a posting left on `account` (its Receipt's balances), or a failed expectation and
// nullopt when the posting didn't touch it.
std::optional<Amount> balanceAfter(const PostingOutcome& outcome, const Account& account) noexcept;

// A posting's refusal, for a failure message ("" when it went through).
std::string refusalWords(const PostingOutcome& outcome) noexcept;

// An account's status, nullopt when there is no such account.
std::optional<AccountStatus> statusOf(const std::optional<AccountData>& account) noexcept;

// A catalog's first error, for a failure message.
std::string firstError(const Catalog& catalog) noexcept;

// A reconciliation's violations, one per line, and why it stopped if it did: for a failure message.
std::string findingsText(const ReconcileReport& report) noexcept;

} // namespace ledger::test
