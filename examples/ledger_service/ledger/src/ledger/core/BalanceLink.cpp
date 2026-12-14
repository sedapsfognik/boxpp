#include "ledger/core/BalanceLink.hpp"

#include <utility>

namespace ledger
{

BalanceLink::BalanceLink(BalanceLinkDef definition, TargetMoneyConfig target) noexcept
  : BalanceLinkDef(std::move(definition))
  , targetMoneyConfig(std::move(target))
{
}

} // namespace ledger
