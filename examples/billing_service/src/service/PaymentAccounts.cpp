#include "generated/cpp/models/PaymentAccountViewValidator.hpp"
#include "generated/cpp/models/PaymentAccountsValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "psps/payplace/PayplaceCardMasks.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"

#include <string>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// Today's GET /public/player_payment_accounts. Every failure answers 503.

boxpp::ServiceResult<PaymentAccounts> BillingService::paymentAccounts(const billing_api::PlayerId& player) noexcept
{
  const boxpp::StorageResult<std::vector<PlayerPaymentMethodData>> methods = storage().paymentMethods(player);
  if (!methods.ok())
  {
    return boxpp::ServiceResult<PaymentAccounts>::ofError(as503(boxpp::asServiceError(boxpp::errorOf(methods))));
  }

  return boxpp::ServiceResult<PaymentAccounts>::of(paymentAccountsOf(*methods.value));
}

PaymentAccounts BillingService::paymentAccountsOf(const std::vector<PlayerPaymentMethodData>& methods) noexcept
{
  std::vector<PaymentAccountView> cards;
  std::vector<PaymentAccountView> ibans;
  for (const PlayerPaymentMethodData& method : methods)
  {
    if (!method.payment_account())
    {
      continue;
    }

    const bool isIban             = method.psp_id() == billing_api::PspId::PayplaceIban;
    const std::string& account    = method.payment_account()->value();
    const PaymentAccountView view = billing::expectValid(PaymentAccountViewValidator::create({
                                                           .id     = method.id(),
                                                           .mask   = isIban ? billing::psps::payplace::maskedIban(account) : account,
                                                           .psp_id = method.psp_id(),
                                                         }),
                                                         "PaymentAccountView");
    (isIban ? ibans : cards).push_back(view);
  }

  return billing::expectValid(PaymentAccountsValidator::create({
                                .cards = cards,
                                .ibans = ibans,
                              }),
                              "PaymentAccounts");
}
