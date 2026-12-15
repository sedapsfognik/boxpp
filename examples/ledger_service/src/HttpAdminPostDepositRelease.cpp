#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRelease.hpp"

#include "LedgerService.hpp"

// POST /deposit/release on the `admin` server: DepositReleased. PRM cleared a held deposit: the whole
// hold repays the player's debt first, the rest becomes available; the hold closes.

BOXPP_HTTP(LedgerService, LedgerService& service, DepositReleased items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::depositReleased));
}
