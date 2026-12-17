#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDebtWriteOff.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /debt/write_off on the `admin` server: DebtWrittenOff. The house forgives the player's whole
// debt in the money type and currency. Actor and comment are required.

BOXPP_HTTP(LedgerService, LedgerService& service, DebtWrittenOff items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::debtWrittenOff));
}
