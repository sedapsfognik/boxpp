#include "billing/accounts/PaymentAccountList.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/providers/payplace/PayplaceCardMasks.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "generated/cpp/models/PaymentAccountViewValidator.hpp"
#include "generated/cpp/models/PaymentAccountsValidator.hpp"

#include <string>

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
    const PaymentAccountView view = expectValid(PaymentAccountViewValidator::create(PaymentAccountView::Fields{
                                                  .id     = method.id(),
                                                  .mask   = isIban ? providers::payplace::maskedIban(account) : account,
                                                  .psp_id = method.psp_id(),
                                                }),
                                                "PaymentAccountView");
    (isIban ? ibans : cards).push_back(view);
  }
  return expectValid(PaymentAccountsValidator::create(PaymentAccounts::Fields{
                       .cards = cards,
                       .ibans = ibans,
                     }),
                     "PaymentAccounts");
}

Outcome<PaymentAccounts> paymentAccounts(Billing& billing, const billing_api::PlayerId& player) noexcept
{
  const Outcome<std::vector<PlayerPaymentMethodData>> methods = billing.storage().read<std::vector<PlayerPaymentMethodData>>(
    [&player](BillingTx& tx)
    {
      return storage::paymentMethods(tx, player);
    });
  if (!methods.ok())
  {
    return Outcome<PaymentAccounts>::fail(*methods.failure);
  }
  return Outcome<PaymentAccounts>::of(paymentAccountsOf(*methods.value));
}

} // namespace billing::accounts
