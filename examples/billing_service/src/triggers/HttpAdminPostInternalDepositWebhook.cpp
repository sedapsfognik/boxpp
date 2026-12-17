#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostInternalDepositWebhook.hpp"

#include "generated/cpp/enums/PspId.hpp"
#include "service/BillingService.hpp"

// POST /internal/deposit_webhook on `admin` (today's POST /public/internal/deposit_webhook): staff approve an
// Internal deposit by its uuid.
// TODO(billing): review — changed from today: public and unauthenticated today (bug B2: anyone could approve any
// deposit at LinkGenerated), here behind the admin server's API key. Today: AccountAPI.cpp:1145, DepositAPI.cpp:1042-1109.
// TODO(billing): review — changed from today: today's body {"transaction_uuid": …} comes wrapped as
// {"body": {"transaction_uuid": …}} (the spec's InternalDepositWebhook; docs/requests/test-internal-psps.md).
// Its failures answer 400 with today's text and no code, as today; today's 500 for an unknown result type can't happen.

BOXPP_HTTP(BillingService, BillingService& service, boxpp::HttpRequest request)
{
  return Result::of(service.depositWebhook(billing_api::PspId::Internal, request));
}
