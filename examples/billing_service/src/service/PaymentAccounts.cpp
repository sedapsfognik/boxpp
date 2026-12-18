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

boxpp::ServiceResult<PaymentAccounts> BillingService::getPaymentAccounts(const billing_api::PlayerId& player) noexcept
{
  const boxpp::StorageResult<std::vector<PlayerPaymentMethodData>> paymentMethods = getStorage().getPaymentMethods(player);
  if (!paymentMethods.ok())
  {
    return boxpp::ServiceResult<PaymentAccounts>::ofError(as503(boxpp::asServiceError(boxpp::errorOf(paymentMethods))));
  }

  return boxpp::ServiceResult<PaymentAccounts>::of(getPaymentAccountsOf(*paymentMethods.value));
}

PaymentAccounts BillingService::getPaymentAccountsOf(const std::vector<PlayerPaymentMethodData>& methods) noexcept
{
  std::vector<PaymentAccountView> cards;
  std::vector<PaymentAccountView> ibans;
  for (const PlayerPaymentMethodData& method : methods)
  {
    if (!method.paymentAccount())
    {
      continue;
    }

    const bool isIban          = method.pspId() == billing_api::PspId::PayplaceIban;
    const std::string& account = method.paymentAccount()->value();

    const PaymentAccountView view = billing::expectValid(PaymentAccountViewValidator::create({
                                                           .id    = method.id(),
                                                           .mask  = isIban ? billing::psps::payplace::getMaskedIban(account) : account,
                                                           .pspId = method.pspId(),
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
