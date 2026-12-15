#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/ProviderAnswer.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"
#include "generated/cpp/models/core/WithdrawalContext.hpp"

#include <string>

#include <boxpp/types/Uuid.hpp>

namespace billing
{

/// One payment provider, as the flows dispatch to it by its PspId (today's IPaymentProvider,
/// typed). Its webhooks are not here: each has its own endpoint and calls its provider's functions
/// directly (src/HttpCallbacksPost…). A provider writes its own status rows through
/// payments::record() (and with them the ledger postings they owe), as today's providers do.
///
/// What a provider doesn't do answers NotSupportedPaymentProvider (the defaults below).
class ProviderIntegration
{
public:
  virtual ~ProviderIntegration() noexcept = default;

  virtual billing_api::PspId provider() const noexcept = 0;

  /// Starts a deposit after its DepositRequestedByPlayer row is committed (today's requestDeposit):
  /// converts and computes the fee, calls the provider, appends the next row (normally
  /// DepositLinkGeneratedByPaymentProvider, or a failure row) in its own transaction, and answers where
  /// to send the player. A BillingFailure it returns after writing its own failure row is passed on as is.
  virtual Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept;

  /// Pays an approved withdrawal out (today's requestWithdrawal from finalizeWithdrawalApproval), inside
  /// the approval's transaction `tx`: what it appends is rolled back with the approval when it fails,
  /// as today. TODO(billing): today's code calls the provider inside the database transaction; so does
  /// this, which holds the payment's lock for the call's duration.
  virtual Outcome<ProviderAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept;

  /// PRM approves a held deposit (Payplace): credits it, inside `tx`.
  virtual Outcome<ProviderAnswer> approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept;

  /// The Internal providers' approval: no external call, the payout recorded at once.
  virtual Outcome<ProviderAnswer> approveWithdrawalByPrm(BillingTx& tx, const WithdrawalContext& context) noexcept;
};

} // namespace billing
