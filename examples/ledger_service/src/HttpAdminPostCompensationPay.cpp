#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCompensationPay.hpp"

#include "LedgerService.hpp"

// POST /compensation/pay on the `admin` server - compensation: the house makes good a problem it caused.
// Compensation: house_compensation_expense → available.

BOXPP_HTTP(LedgerService, LedgerService& service, CompensationPaid items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::compensationPaid));
}
