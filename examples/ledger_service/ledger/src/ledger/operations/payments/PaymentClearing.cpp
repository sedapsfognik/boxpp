#include "ledger/operations/payments/PaymentClearing.hpp"

#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/Shards.hpp"
#include "ledger/operations/chart/ShardCount.hpp"

namespace ledger::operations::payments
{

Account transactionClearingAccount(const PaymentProvider provider, const MoneyConfig& moneyConfig, const boxpp::Uuid& transactionId) noexcept
{
  return pspClearingAccount(provider, moneyConfig, shardOf(transactionId, chart::shardCount(AccountType::PspClearing)));
}

} // namespace ledger::operations::payments
