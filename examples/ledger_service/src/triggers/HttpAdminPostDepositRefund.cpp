#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRefund.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /deposit/refund on the `admin` server: DepositRefunded. PRM refunded a held deposit to the
// payer: the whole hold goes back to the provider; the hold closes. The body says why (80-82).

BOXPP_HTTP(LedgerService, LedgerService& service, DepositRefunded items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::depositRefunded));
}
