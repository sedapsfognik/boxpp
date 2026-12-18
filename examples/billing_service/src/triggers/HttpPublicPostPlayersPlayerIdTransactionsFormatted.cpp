#include "generated/cpp/service/BillingService/endpoints/HttpPublicPostPlayersPlayerIdTransactionsFormatted.hpp"

#include "service/BillingService.hpp"

// POST /players/{player_id}/transactions/formatted on `public` (today's POST /public/transactions/formatted): the CSV report.

BOXPP_HTTP(BillingService, BillingService& service, PlayerPath query, TransactionSearch body)
{
  return Result::of(service.getFormattedTransactions(query->player_id(), *body));
}
