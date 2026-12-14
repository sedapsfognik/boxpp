#include "support/TestMoney.hpp"

#include "FundsValidator.hpp"
#include "support/TestValues.hpp"

namespace ledger::test
{

Funds funds(const MoneyConfig& moneyConfig, const std::int64_t amount) noexcept
{
  return make<FundsValidator>({
    .money_type_id = moneyConfig.money_type_id(),
    .currency_id   = moneyConfig.currency_id(),
    .amount        = strong<PositiveCents>(amount),
  });
}

} // namespace ledger::test
