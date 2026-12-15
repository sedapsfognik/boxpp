#pragma once

#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/PaymentAccounts.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodData.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <vector>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::accounts
{

/// The saved methods as the player sees them (PPM:223-246, DA:1009-1040): those with an account, oldest first;
/// PayplaceIban's under `ibans`, masked (it stores the full IBAN), every other provider's under `cards` as stored.
PaymentAccounts paymentAccountsOf(const std::vector<PlayerPaymentMethodData>& methods) noexcept;

/// Today's GET /public/player_payment_accounts.
Outcome<PaymentAccounts> paymentAccounts(Billing& billing, const billing_api::PlayerId& player) noexcept;

} // namespace billing::accounts
