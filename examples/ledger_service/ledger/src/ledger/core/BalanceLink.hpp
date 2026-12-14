#pragma once

#include "BalanceLinkDef.hpp"
#include "MoneyConfig.hpp"

#include <functional>
#include <optional>

namespace ledger
{

// Invariant I11: the chart's BalanceLinkDef (two account types whose balances move in a fixed ratio
// across money configs: for every money config M holding `source` accounts, Σ source(M) x ratio +
// Σ target(targetMoneyConfig(M)) == 0, and a target money config with no source holds 0), and the
// money config mapping a model can't hold. Example: rake points issued (-Σ issuer) == house_rake x 10^6.
struct BalanceLink : BalanceLinkDef
{
  // The target money config of a balance link for a source money config; nullopt when the source
  // has none.
  using TargetMoneyConfig = std::function<std::optional<MoneyConfig>(const MoneyConfig&)>;

  TargetMoneyConfig targetMoneyConfig = nullptr;

  BalanceLink(BalanceLinkDef definition, TargetMoneyConfig target) noexcept;
};

} // namespace ledger
