#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/providers/fourbill/FourBillGateway.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/ProviderAnswer.hpp"
#include "generated/cpp/models/core/WithdrawalContext.hpp"

namespace billing
{
class Billing;
} // namespace billing

namespace billing::providers::fourbill
{

/// Pays an approved withdrawal out through the gateway's method, inside the approval's transaction `tx`
/// (today's FourBillPixPp / FourBillMercadoPagoPp::requestWithdrawal, Pix.cpp:219-373, MP.cpp:231-385, and
/// FourBillPp::createWithdrawalTransaction, called by finalizeWithdrawalApproval, WithdrawalAPI.cpp:1293-1378):
/// converts the withdrawn amount to the provider's currency less the fee, asks 4bill for the payout, writes
/// WithdrawalRequestApprovedByPaymentProvider (amount and fee in the provider's currency) and the player's
/// WithdrawalRequestApproveByPp notification, and answers today's {"withdrawal_info": …}. Any failure rolls
/// the approval back; a refused payout is providerFailed.
Outcome<ProviderAnswer> requestPayout(Billing& billing, const FourBillGateway& gateway, BillingTx& tx, const WithdrawalContext& context) noexcept;

} // namespace billing::providers::fourbill
