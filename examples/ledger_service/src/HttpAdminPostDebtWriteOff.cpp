#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDebtWriteOff.hpp"

#include "LedgerService.hpp"

// POST /debt/write_off on the `admin` server: DebtWrittenOff. The house forgives the player's whole
// debt in the money type and currency. Actor and comment are required.

BOXPP_HTTP(LedgerService, LedgerService& service, DebtWrittenOff items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::debtWrittenOff));
}
