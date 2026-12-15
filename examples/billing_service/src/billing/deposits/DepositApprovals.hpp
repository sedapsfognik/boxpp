#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/requests/DepositApproveByPrm.hpp"

#include <optional>
#include <string>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::deposits
{

/// Today's comment on a PRM approval (DA:1932-1934): "Deposit approved by Telegram user id: N" when a Telegram
/// user approved, else the comment sent (empty when none).
std::string approvalComment(const DepositApproveByPrm& approval) noexcept;

/// Today's POST /private/deposit_approve (DA:1922-2000; §1.4): in one transaction, the payment locked, only a
/// PayplaceCard or PayplaceIban deposit, the provider's approveDepositByPrm, the BalanceUpdated event
/// (DepositApproveByPp, bonuses updated) and, but for IBAN, the fiscal receipt request; the ledger posting is
/// delivered after the commit.
std::optional<BillingFailure> approveDepositByPrm(Billing& billing, const DepositApproveByPrm& approval) noexcept;

} // namespace billing::deposits
