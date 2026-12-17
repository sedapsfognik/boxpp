#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCompensationPay.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /compensation/pay on the `admin` server - compensation: the house makes good a problem it caused.
// Compensation: house_compensation_expense → available.

BOXPP_HTTP(LedgerService, LedgerService& service, CompensationPaid items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::compensationPaid));
}
