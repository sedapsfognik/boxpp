#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRefund.hpp"

#include "LedgerService.hpp"

// POST /deposit/refund on the `admin` server: DepositRefunded. PRM refunded a held deposit to the
// payer: the whole hold goes back to the provider; the hold closes. The body says why (80-82).

BOXPP_HTTP(LedgerService, LedgerService& service, DepositRefunded items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::depositRefunded));
}
