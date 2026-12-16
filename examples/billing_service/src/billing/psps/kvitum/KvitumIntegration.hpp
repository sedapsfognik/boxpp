#pragma once

#include "billing/psps/PspIntegration.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::psps::kvitum
{

/// Kvitum (provider 10, today's KvitumPp): a hosted payment page in UAH. A deposit is a signed page URL
/// billing builds for the player's browser (no call to Kvitum); Kvitum answers with a signed form callback
/// (KvitumSignature), recorded by KvitumWebhooks. Deposits only: withdrawals and PRM approvals are the base class's refusals (today's
/// stubs answer an empty object, KvitumPp.cpp:28-36, 467-477).
/// TODO(billing): Kvitum is archived (V1.284), yet today's deposit path doesn't check it (bug 13); the
/// core's check, if any, decides. Today: DepositAPI.cpp:314-511.
class KvitumIntegration : public PspIntegration
{
public:
  explicit KvitumIntegration(BillingService& billing) noexcept;

  billing_api::PspId psp() const noexcept override;

  /// Today's KvitumPp::requestDeposit (KvitumPp.cpp:210-348): converts the request to UAH, adds the fee,
  /// signs the page URL and records DepositLinkGeneratedByPaymentProvider with the URL as the request and
  /// the fee in the base currency. A failed conversion records DepositCurrencyConversionFailed and answers
  /// Internal DepositCurrencyConversionFailed; whatever today's code throws is Internal
  /// DepositPreparationFailed with no row (the core records it).
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept override;

private:
  /// POST /kvitum/deposit_webhook (today's AccountAPI::processKvitumDepositWebhook): the form read as
  /// received (KvitumForm), validated as a KvitumDepositCallback, and its `sign` checked with the secret key
  /// (today's checkSignatures, KvitumPp.cpp:350-361).
  std::optional<boxpp::ServiceError> checkDepositSignature(const boxpp::HttpRequest& request) const noexcept override;

  /// Today's KvitumPp::processDepositWebhook: the row for the deposit the callback's shop_order_id names.
  std::optional<boxpp::ServiceError> depositWebhook(const boxpp::HttpRequest& request) noexcept override;

  BillingService& billing_;
};

} // namespace billing::psps::kvitum
