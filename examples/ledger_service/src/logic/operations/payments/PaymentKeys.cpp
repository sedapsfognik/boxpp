#include "logic/operations/payments/PaymentKeys.hpp"

#include "logic/core/ExpectValid.hpp"

namespace ledger::operations::payments
{

IdempotencyKey getIdempotencyKey(const boxpp::Uuid& transactionId, const std::string& operation) noexcept
{
  return expectValid(IdempotencyKey::create(transactionId.value() + ":" + operation), "payment idempotency key");
}

} // namespace ledger::operations::payments
