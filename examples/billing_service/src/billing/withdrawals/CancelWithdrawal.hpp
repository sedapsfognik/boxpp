#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/types/PaymentTransactionRowId.hpp"

#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

/// Today's cancelWithdrawalImpl (WithdrawalAPI.cpp:2310-2397), shared by the player's, the PRM's and the
/// Risk Manager's cancel, inside the caller's transaction: reads the withdrawal's original request row
/// `requestRowId`, locks the payment, checks the transition to `type`, appends the `type` row (the
/// original's amount and fee, `comment` as its response) with the money back to available (WithdrawalReturned
/// of the original's amount + fee + country tax, under `reason`) and the BalanceUpdated notice. The
/// caller delivers the posting after its commit. BadRequest NoRequestedTransactionsToApproveWithdrawalByPrm
/// when there is no such row; IncorrectPreviousTransactionTypeId when the payment has moved on.
boxpp::ServiceResult<PaymentTransactionData> cancelWithdrawal(BillingTx& tx,
                                                              const BillingSettings& settings,
                                                              const billing_api::PaymentTransactionRowId& requestRowId,
                                                              billing_api::TransactionType type,
                                                              billing_api::UpdateBalanceReason reason,
                                                              const std::string& comment) noexcept;

} // namespace billing::withdrawals
