#include "support/Fund.hpp"

#include "ledger/templates/other/OtherTemplates.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/TestValues.hpp"

#include <gtest/gtest.h>

namespace ledger::test
{

void fund(Ledger& ledger, const Account& account, const Amount amount, const std::string& key) noexcept
{
  const PostingOutcome outcome =
    ledger.post(templates::balance::opened(account, strong<PositiveCents>(amount), UpdateBalanceReason::Initial, strong<IdempotencyKey>(key)));
  EXPECT_EQ(outcome.result(), PostingResult::Posted) << "fund failed: " << refusalWords(outcome);
}

} // namespace ledger::test
