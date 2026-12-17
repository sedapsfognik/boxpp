#include "support/Fund.hpp"

#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/TestValues.hpp"

#include <gtest/gtest.h>

namespace ledger::test
{

void fund(Ledger& ledger, const Account& account, const std::int64_t amount, const std::string& key) noexcept
{
  const PostingOutcome outcome =
    ledger.post(ledger::operations::balance::opened(account, strong<PositiveCents>(amount), UpdateBalanceReason::Initial, strong<IdempotencyKey>(key)));

  EXPECT_EQ(outcome.result(), PostingResult::Posted) << "fund failed: " << refusalWords(outcome);
}

} // namespace ledger::test
