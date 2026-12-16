#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/PspAnswer.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"
#include "generated/cpp/models/core/WithdrawalContext.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <memory>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

class BillingService;

namespace billing_api
{
class PayplaceApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::psps::payplace
{

/// What the three Payplace providers share (today's PayplacePp base class, PayplacePp.cpp): an invoice for a
/// deposit, a payout for an approved withdrawal, a PRM's approval of a held deposit, each for one provider
/// (PayplaceIban, PayplaceCard or PayplaceAppleGooglePay) with its commerce accounts' clients.
///
/// TODO(account_service): today the KYC full name is normalised again before it is sent (normalizeFullName,
/// api/utils/NameNormalizer.cpp, 700 lines: Unicode recomposition, Latin look-alikes, stray spaces;
/// PayplacePp.cpp:184,1557); it is not ported: KycPersonalData.full_name must come normalised, as
/// KycAidClient stores it (payplace.md N18).
class PayplaceGateway
{
public:
  PayplaceGateway(BillingService& billing, billing_api::PspId psp) noexcept;

  /// Today's requestDeposit (PayplacePp.cpp:176-386) with the KYC data of context.profile.kyc.
  boxpp::ServiceResult<DepositStarted> requestDeposit(const DepositContext& context) noexcept;

  /// Today's requestWithdrawal (PayplacePp.cpp:1245-1449) inside the approval's transaction, with the KYC
  /// full name and tax id as the payee (finalizeWithdrawalApproval, WithdrawalAPI.cpp:1466-1560).
  boxpp::ServiceResult<PspAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept;

  /// Today's approveDepositByPrm (PayplacePp.cpp:57-174) inside the core's transaction: credits a deposit the
  /// webhook or the pre-auth job held (rows 56-58). Its answer is today's JSON, `fiscal_request` included; the core
  /// notifies the player and asks for the receipt (not for IBAN).
  boxpp::ServiceResult<PspAnswer> approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept;

private:
  /// Appends a deposit's own failure row: DepositCurrencyConversionFailed or
  /// DepositLinkGenerationByPaymentProviderFailed, in its own transaction, as today's lambdas.
  std::optional<boxpp::ServiceError> recordDepositFailure(const DepositContext& context, const NewPaymentTransactionData::Fields& fields) noexcept;

  BillingService& billing_;
  const billing_api::PspId psp_;
  /// Null when billing has no Payplace settings: every payment is refused then.
  std::shared_ptr<billing_api::PayplaceApiApiClient> payin_;
  std::shared_ptr<billing_api::PayplaceApiApiClient> payout_;
};

} // namespace billing::psps::payplace
