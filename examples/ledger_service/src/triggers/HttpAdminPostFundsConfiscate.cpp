#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostFundsConfiscate.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /funds/confiscate on the `admin` server: FundsConfiscated. Money taken from a player for good,
// from available, pending withdrawal or a withheld withdrawal (named by its transaction). Actor and
// comment are required.

BOXPP_HTTP(LedgerService, LedgerService& service, FundsConfiscated items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::fundsConfiscated));
}
