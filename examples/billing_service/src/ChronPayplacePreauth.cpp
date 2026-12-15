#include "generated/cpp/service/BillingService/endpoints/ChronPayplacePreauth.hpp"

#include "billing/providers/payplace/PayplacePreauth.hpp"
#include "src/glue/BillingLifetime.hpp"

#include <optional>

#include <boxpp/service/chron/ChronResult.hpp>

// chron/payplace_preauth (every 15 s, not on start): captures or voids Payplace card holds (today's PayplaceCardPp
// thread, every payments.payplace.check_deposit_frequency_ms). A job never overlaps itself.
// TODO(billing): today the period is a setting; here it is the spec's.

BOXPP_CHRON(BillingService)
{
  const std::optional<BillingFailure> failed = billing::providers::payplace::runPreauth(billing_service::app());
  return failed ? boxpp::ChronResult::error(failed->description()) : boxpp::ChronResult::ok();
}
