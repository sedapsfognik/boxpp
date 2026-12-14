#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetPlayersPlayerIdPaymentAccounts.hpp"

#include "billing/accounts/PaymentAccountList.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /players/{player_id}/payment_accounts on `public` (today's GET /public/player_payment_accounts).

BOXPP_HTTP(BillingService, PlayerPath, query)
{
  const billing::Outcome<PaymentAccounts> accounts = billing::accounts::paymentAccounts(billing_service::app(), query->player_id());
  return accounts.ok() ? Result::ok(*accounts.value) : billing_service::answerUnavailable<Result>(*accounts.failure);
}
