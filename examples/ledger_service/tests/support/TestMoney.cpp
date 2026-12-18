#include "support/TestMoney.hpp"

#include "FundsValidator.hpp"
#include "support/TestValues.hpp"

namespace ledger::test
{

Funds funds(const MoneyConfig& moneyConfig, const std::int64_t amount) noexcept
{
  return make<FundsValidator>({
    .moneyTypeId = moneyConfig.moneyTypeId(),
    .currencyId  = moneyConfig.currencyId(),
    .amount      = strong<PositiveCents>(amount),
  });
}

} // namespace ledger::test
