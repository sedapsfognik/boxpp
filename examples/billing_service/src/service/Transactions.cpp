#include "generated/cpp/models/TransactionPageValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/transactions/PaymentGroups.hpp"
#include "logic/transactions/TransactionSearches.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's POST /public/transactions (requestTransactions, GE:809-859). A refusal answers 400, a database that
// failed 503.

boxpp::ServiceResult<TransactionPage> BillingService::getTransactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> from = billing::transactions::getBound(search.from(), false, std::nullopt);

  const boxpp::ServiceResult<std::optional<std::chrono::system_clock::time_point>> to = billing::transactions::getBound(search.to(), true, std::nullopt);
  if (!from.ok() || !to.ok())
  {
    return boxpp::ServiceResult<TransactionPage>::ofError(as400Or503(from.ok() ? *to.error : *from.error));
  }

  if (const std::optional<boxpp::ServiceError> refused = billing::transactions::getTimeRangeRefusal(*from.value, *to.value))
  {
    return boxpp::ServiceResult<TransactionPage>::ofError(as400Or503(*refused));
  }

  logDroppedStatuses(search);
  // TODO(billing): today one grouped SQL query pages in the database (GE:401-450); here the player's rows are
  // read and grouped in memory.
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> allPlayerRows = getStorage().getAllPlayerRows(player);
  if (!allPlayerRows.ok())
  {
    return boxpp::ServiceResult<TransactionPage>::ofError(as400Or503(boxpp::asServiceError(boxpp::errorOf(allPlayerRows))));
  }

  return boxpp::ServiceResult<TransactionPage>::of(
    getTransactionPage(*allPlayerRows.value, search, *from.value, *to.value, getSettings().transactions_history_max_count()));
}

TransactionPage BillingService::getTransactionPage(const std::vector<PaymentTransactionData>& rows,
                                                   const TransactionSearch& search,
                                                   const std::optional<std::chrono::system_clock::time_point>& from,
                                                   const std::optional<std::chrono::system_clock::time_point>& to,
                                                   const std::uint32_t limitMax) noexcept
{
  const std::vector<PaymentTransactionData> latest =
    billing::transactions::getLatestOfPayments(rows, from, to, billing::transactions::getSearchedStatuses(search.statuses()));

  const std::uint64_t limit = std::min<std::uint64_t>(billing::transactions::getSearchedLimit(search), limitMax);
  return billing::expectValid(TransactionPageValidator::create({
                                .data      = billing::transactions::getPage(latest, billing::transactions::getSearchedOffset(search), limit),
                                .total     = static_cast<std::uint64_t>(latest.size()),
                                .limit_max = limitMax,
                              }),
                              "TransactionPage");
}
