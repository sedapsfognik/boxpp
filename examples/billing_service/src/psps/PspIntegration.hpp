#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/PspAnswer.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"
#include "generated/cpp/models/core/WithdrawalContext.hpp"
#include "storage/BillingTx.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/http/HttpRequest.hpp>
#include <boxpp/types/Uuid.hpp>

namespace billing
{

/// One payment provider, as the flows dispatch to it by its PspId (today's IPsp,
/// typed), and as its webhooks reach it: each webhook's handler (src/HttpCallbacks…, the admin
/// src/HttpAdminPost{Test,Internal}…Webhook) finds the integration by its PspId and calls
/// receiveDepositWebhook() or receiveWithdrawalWebhook(), which check the provider's signature over the
/// request as received before the webhook reads anything else. A provider writes its own status rows
/// through payments::record() (and with them the ledger postings they owe), as today's providers do.
///
/// What a provider doesn't do answers NotSupportedPaymentProvider (the defaults below); a webhook it
/// doesn't have answers NotFound, and a signature it doesn't have is nothing to check.
class PspIntegration
{
public:
  virtual ~PspIntegration() noexcept = default;

  /// The integration of `psp` among `integrations` (BillingService's, PspIntegrations), nullptr for a provider
  /// billing has none for (1-4, retired before it).
  static PspIntegration* find(const std::map<billing_api::PspId, std::unique_ptr<PspIntegration>>& integrations, billing_api::PspId psp) noexcept;
  virtual billing_api::PspId getPsp() const noexcept = 0;

  /// Starts a deposit after its DepositRequestedByPlayer row is committed (today's requestDeposit):
  /// converts and computes the fee, calls the provider, appends the next row (normally
  /// DepositLinkGeneratedByPaymentProvider, or a failure row) in its own transaction, and answers where
  /// to send the player. A boxpp::ServiceError it returns after writing its own failure row is passed on as is.
  virtual boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept;

  /// Pays an approved withdrawal out (today's requestWithdrawal from finalizeWithdrawalApproval), inside
  /// the approval's transaction `tx`: what it appends is rolled back with the approval when it fails,
  /// as today. TODO(billing): today's code calls the provider inside the database transaction; so does
  /// this, which holds the payment's lock for the call's duration.
  virtual boxpp::ServiceResult<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept;

  /// PRM approves a held deposit (Payplace): credits it, inside `tx`.
  virtual boxpp::ServiceResult<PspAnswer> approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept;

  /// The Internal providers' approval: no external call, the payout recorded at once.
  virtual boxpp::ServiceResult<PspAnswer> approveWithdrawalByPrm(BillingTx& tx, const WithdrawalContext& context) noexcept;

  /// A deposit webhook as received: checkDepositSignature(), then, when it holds, depositWebhook().
  /// std::nullopt: answered 200; otherwise the failure is the answer.
  std::optional<boxpp::ServiceError> receiveDepositWebhook(const boxpp::HttpRequest& request) noexcept;

  /// A withdrawal webhook as received: checkWithdrawalSignature(), then, when it holds, withdrawalWebhook().
  std::optional<boxpp::ServiceError> receiveWithdrawalWebhook(const boxpp::HttpRequest& request) noexcept;

protected:
  /// The provider's signature of a deposit webhook, over the request as received: std::nullopt when it
  /// holds, otherwise why the webhook is refused. Default: nothing to check.
  virtual std::optional<boxpp::ServiceError> checkDepositSignature(const boxpp::HttpRequest& request) const noexcept;

  /// The same for a withdrawal webhook (Payplay signs each direction with its own key).
  virtual std::optional<boxpp::ServiceError> checkWithdrawalSignature(const boxpp::HttpRequest& request) const noexcept;

  /// A deposit webhook whose signature holds. std::nullopt: answered 200. Default: NotFound, the
  /// provider has no deposit webhook.
  virtual std::optional<boxpp::ServiceError> depositWebhook(const boxpp::HttpRequest& request) noexcept;

  /// A withdrawal webhook whose signature holds. Default: NotFound, the provider has no withdrawal webhook.
  virtual std::optional<boxpp::ServiceError> withdrawalWebhook(const boxpp::HttpRequest& request) noexcept;
};

/// The providers' integrations by their PspId: BillingService holds them and hands them to the steps that
/// dispatch to a provider (PspIntegration::find).
using PspIntegrations = std::map<billing_api::PspId, std::unique_ptr<PspIntegration>>;

} // namespace billing
