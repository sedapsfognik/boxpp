#include "generated/cpp/service/BillingService/endpoints/ChronPayplacePreauth.hpp"

#include "service/BillingService.hpp"

#include <boxpp/service/chron/ChronResult.hpp>

// chron/payplace_preauth (every 15 s, not on start): captures or voids Payplace card holds (today's PayplaceCardPp
// thread, every payments.payplace.check_deposit_frequency_ms). A job never overlaps itself.
// TODO(billing): today the period is a setting; here it is the spec's.

BOXPP_CHRON(BillingService, BillingService& service)
{
  return boxpp::ChronResult::of(service.payplacePreauth());
}
