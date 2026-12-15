#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/ProviderAnswer.hpp"
#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/core/DepositContext.hpp"
#include "generated/cpp/models/core/WithdrawalContext.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <memory>
#include <optional>
#include <string>

#include <boxpp/types/Uuid.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing_api
{
class PayplaceApiApiClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::providers::payplace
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
  PayplaceGateway(billing::Billing& billing, billing_api::PspId provider) noexcept;

  /// Today's requestDeposit (PayplacePp.cpp:176-386) with the KYC data of context.profile.kyc.
  Outcome<DepositStarted> requestDeposit(const DepositContext& context) noexcept;

  /// Today's requestWithdrawal (PayplacePp.cpp:1245-1449) inside the approval's transaction, with the KYC
  /// full name and tax id as the payee (finalizeWithdrawalApproval, WithdrawalAPI.cpp:1466-1560).
  Outcome<ProviderAnswer> requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept;

  /// Today's approveDepositByPrm (PayplacePp.cpp:57-174) inside the core's transaction: credits a deposit the
  /// webhook or the pre-auth job held (rows 56-58). Its answer is today's JSON, `fiscal_request` included; the core
  /// notifies the player and asks for the receipt (not for IBAN).
  Outcome<ProviderAnswer> approveDepositByPrm(BillingTx& tx, const boxpp::Uuid& transactionUuid, const std::string& comment) noexcept;

private:
  /// Appends a deposit's own failure row: DepositCurrencyConversionFailed or
  /// DepositLinkGenerationByPaymentProviderFailed, in its own transaction, as today's lambdas.
  std::optional<BillingFailure> recordDepositFailure(const DepositContext& context, const NewPaymentTransactionData::Fields& fields) noexcept;

  billing::Billing& billing_;
  const billing_api::PspId provider_;
  /// Null when billing has no Payplace settings: every payment is refused then.
  std::shared_ptr<billing_api::PayplaceApiApiClient> payin_;
  std::shared_ptr<billing_api::PayplaceApiApiClient> payout_;
};

} // namespace billing::providers::payplace
