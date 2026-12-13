#include "ledger/core/BalanceLink.hpp"

#include <utility>

namespace ledger
{

BalanceLink::BalanceLink(BalanceLinkDef def, TargetMoneyConfig target) noexcept : BalanceLinkDef(std::move(def)), targetMoneyConfig(std::move(target))
{
}

} // namespace ledger
