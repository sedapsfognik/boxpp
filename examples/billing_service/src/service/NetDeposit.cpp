#include "generated/cpp/models/NetDepositValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/deposits/CentsValues.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's GET /public/deposit/net (requestNetDeposit, GE:1282-1326). Every failure answers 503.

boxpp::ServiceResult<NetDeposit> BillingService::getNetDeposit(const NetDepositQuery& query) noexcept
{
  // TODO(billing): today one SUM/MIN/MAX query (GE:1298-1310); here the player's rows of the two types are read
  // and summed.
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows =
    getStorage().getPlayerRows(query.playerId(),
                               {
                                 billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider,
                                 billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
                               },
                               std::nullopt);

  if (!rows.ok())
  {
    return boxpp::ServiceResult<NetDeposit>::ofError(as503(boxpp::asServiceError(boxpp::errorOf(rows))));
  }

  return boxpp::ServiceResult<NetDeposit>::of(getNetDepositOf(*rows.value, query));
}

NetDeposit BillingService::getNetDepositOf(const std::vector<PaymentTransactionData>& rows, const NetDepositQuery& query) noexcept
{
  std::int64_t sum = 0;
  std::optional<std::chrono::system_clock::time_point> from;
  std::optional<std::chrono::system_clock::time_point> to;
  for (const PaymentTransactionData& row : rows)
  {
    const bool counted = (row.typeId() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider ||
                          row.typeId() == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider) &&
                         row.moneyTypeId() == query.moneyTypeId() && row.currencyId() == query.currencyId();

    if (!counted)
    {
      continue;
    }

    sum += row.amount().value();
    from = !from || row.createdAt() < *from ? row.createdAt() : *from;
    to   = !to || row.createdAt() > *to ? row.createdAt() : *to;
  }

  return billing::expectValid(NetDepositValidator::create({
                                .value = billing::deposits::getAnyCents(sum),
                                .from  = from,
                                .to    = to,
                              }),
                              "NetDeposit");
}
