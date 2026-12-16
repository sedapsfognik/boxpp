#include "billing/accounts/PaymentAccountList.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/psps/payplace/PayplaceCardMasks.hpp"
#include "billing/storage/BillingStorage.hpp"
#include "generated/cpp/models/PaymentAccountViewValidator.hpp"
#include "generated/cpp/models/PaymentAccountsValidator.hpp"

#include <string>

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::accounts
{

PaymentAccounts paymentAccountsOf(const std::vector<PlayerPaymentMethodData>& methods) noexcept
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
    const PaymentAccountView view = expectValid(PaymentAccountViewValidator::create({
                                                  .id     = method.id(),
                                                  .mask   = isIban ? psps::payplace::maskedIban(account) : account,
                                                  .psp_id = method.psp_id(),
                                                }),
                                                "PaymentAccountView");
    (isIban ? ibans : cards).push_back(view);
  }

  return expectValid(PaymentAccountsValidator::create({
                       .cards = cards,
                       .ibans = ibans,
                     }),
                     "PaymentAccounts");
}

boxpp::ServiceResult<PaymentAccounts> paymentAccounts(BillingService& billing, const billing_api::PlayerId& player) noexcept
{
  const boxpp::StorageResult<std::vector<PlayerPaymentMethodData>> methods = billing.storage().paymentMethods(player);
  if (!methods.ok())
  {
    return boxpp::ServiceResult<PaymentAccounts>::ofError(boxpp::errorOf(methods));
  }

  return boxpp::ServiceResult<PaymentAccounts>::of(paymentAccountsOf(*methods.value));
}

} // namespace billing::accounts
