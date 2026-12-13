#include "ledger/templates/payments/PaymentKeys.hpp"

#include "ledger/core/Certain.hpp"

namespace ledger::templates::payments
{

namespace
{

IdempotencyKey keyOf(const boxpp::Uuid& transactionId, const std::string& state) noexcept
{
  return certain(IdempotencyKey::create(transactionId.value() + ":" + state), "payment idempotency key");
}

} // namespace

IdempotencyKey idempotencyKey(const boxpp::Uuid& transactionId, const std::optional<DepositExtras>& extras, const std::string& ownState) noexcept
{
  return keyOf(transactionId, extras && extras->state() ? extras->state()->value() : ownState);
}

IdempotencyKey idempotencyKey(const boxpp::Uuid& transactionId, const std::optional<WithdrawalExtras>& extras, const std::string& ownState) noexcept
{
  return keyOf(transactionId, extras && extras->state() ? extras->state()->value() : ownState);
}

} // namespace ledger::templates::payments
