#include "ledger/templates/payments/PaymentKeys.hpp"

#include "ledger/core/ExpectValid.hpp"

namespace ledger::templates::payments
{

IdempotencyKey idempotencyKey(const boxpp::Uuid& transactionId, const std::string& operation) noexcept
{
  return expectValid(IdempotencyKey::create(transactionId.value() + ":" + operation), "payment idempotency key");
}

} // namespace ledger::templates::payments
