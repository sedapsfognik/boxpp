#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/MoneyConfigValidator.hpp"
#include "generated/cpp/models/WithdrawalStartedValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/StoredRequest.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/UuidGeneration.hpp>

// Today's POST /public/withdrawal (V2, WithdrawalAPI.cpp:620-830): one withdrawal to the requisite the request
// names (or the saved method's), after the limits; its hold goes to the ledger at least once with the request's
// row. A refusal answers 400, a database or a service that failed 503.

boxpp::ServiceResult<WithdrawalStarted> BillingService::requestWithdrawal(const billing_api::PlayerId& player, const WithdrawalRequest& request) noexcept
{
  // TODO(billing): review — changed from today: the player comes from the path (the gateway authenticated
  // them; today the JWT).
  // TODO(billing): today a body without valid funds answered 400 FundsExtractionFailed, an amount <= 0
  // 400 WithdrawalZeroFundsAmount, an unknown provider 400 WithdrawalInvalidPaymentProviderId (after a
  // truncation to 8 bits, bug B26); here boxpp refuses such a body (400, no code). Not restricted to real
  // money, as today. Today: WithdrawalAPI.cpp:638-654.
  const billing_api::PspId pspId = request.pspId();
  const std::int64_t amount      = request.funds().amount().value();

  const boxpp::ServiceResult<std::optional<std::string>> methodRequisite = getMethodRequisite(getStorage(), player, request);
  if (!methodRequisite.ok())
  {
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(as400Or503(*methodRequisite.error));
  }

  const bool ibanPsp           = usesIbanRequisite(pspId);
  const std::string cardNumber = !ibanPsp && *methodRequisite.value ? **methodRequisite.value : request.cardNumber().value_or(std::string());
  const std::string iban = ibanPsp && *methodRequisite.value ? **methodRequisite.value : request.iban() ? std::string(request.iban()->value()) : std::string();
  if (pspId == billing_api::PspId::Internal && cardNumber.empty())
  {
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(
      as400Or503(billing::badRequest(billing_api::WithdrawalErrorCode::WithdrawalInvalidCardNumber, "invalid \"card_number\" field")));
  }

  if (ibanPsp && iban.empty())
  {
    // TODO(billing): today's code for a missing IBAN is DepositErrorCode::InvalidCardNumber (15), which
    // collides with WithdrawalErrorCode 15 (bug B25); kept. Today: WithdrawalAPI.cpp:706-709.
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(
      as400Or503(billing::badRequest(billing_api::DepositErrorCode::InvalidCardNumber, "invalid \"iban\" field")));
  }

  const MoneyConfig moneyConfig = billing::expectValid(MoneyConfigValidator::create({
                                                         .moneyTypeId = request.funds().moneyTypeId(),
                                                         .currencyId  = request.funds().currencyId(),
                                                       }),
                                                       "MoneyConfig");

  // TODO(billing): review — changed from today: the balance is the ledger's available balance (today an
  // unlocked read of the balance table, dereferenced unchecked when the player had none, bug B22).
  const boxpp::ServiceResult<billing_api::Cents> availableBalance = getLedger().getAvailableBalance(player, moneyConfig);
  if (!availableBalance.ok())
  {
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(as400Or503(*availableBalance.error));
  }

  const boxpp::ServiceResult<BillingPlayerProfile> profile = getPlayers().getProfile(player);
  if (!profile.ok())
  {
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(as400Or503(*profile.error));
  }

  const std::string externalId      = ibanPsp ? iban : cardNumber;
  const std::int64_t availableCents = availableBalance.value->value();

  const boxpp::ServiceResult<WithdrawalLimitVerdict> verdict = getStorage().read<WithdrawalLimitVerdict>(
    [this, &profile, availableCents, &moneyConfig, amount, pspId, &externalId](billing::BillingTx& tx)
    {
      return checkWithdrawalLimits(getPlayers(), getSettings(), tx, *profile.value, availableCents, moneyConfig, amount, pspId, externalId);
    });

  if (!verdict.ok())
  {
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(as400Or503(*verdict.error));
  }

  const boxpp::ServiceResult<WithdrawalRequest> withdrawalRequestToKeep = getWithdrawalRequestToKeep(request, cardNumber, iban);
  if (!withdrawalRequestToKeep.ok())
  {
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(as400Or503(*withdrawalRequestToKeep.error));
  }

  const std::string storedRequest = billing::withdrawals::getStoredRequestJson(*withdrawalRequestToKeep.value);

  const std::int64_t allowed = verdict.value->corrected().value();
  if (allowed < amount)
  {
    // No code is today's 0, which today's text names "Invalid" as every code its names lack.
    const std::optional<billing_api::WithdrawalErrorCode> errorCode = verdict.value->errorCode();
    const std::string codeName                                      = errorCode ? billing_api::toStringStd(*errorCode) : std::string("Invalid");

    const std::string description =
      "request failed due to limit[" + codeName + "] -> requested: " + std::to_string(amount) + ", allowed: " + std::to_string(allowed);

    const boxpp::ServiceResult<PaymentTransactionData> failed =
      recordWithdrawalLimitFailure(getStorage(), getSettings(), player, moneyConfig, amount, pspId, std::nullopt, storedRequest, description);

    if (!failed.ok())
    {
      return boxpp::ServiceResult<WithdrawalStarted>::ofError(as400Or503(*failed.error));
    }

    // TODO(boxpp): today's 400 also carries the failure row's `id` and `uuid` beside the error; boxpp's
    // Error has only `error` and `code`. Today: WithdrawalAPI.cpp:767-771.
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(
      as400Or503(errorCode ? billing::badRequest(*errorCode, description) : billing::badRequest(description)));
  }

  const boxpp::Uuid uuid = boxpp::generateUuid();
  // TODO(billing): today's notice passes the card holder's name where the crypto wallet goes and drops the
  // phone and the wallet (its arguments are shifted by one); kept. Today: WithdrawalAPI.cpp:800-810.
  const BalanceUpdated::Fields notice{
    .playerId        = player,
    .reason          = billing_api::UpdateBalanceReason::WithdrawalRequestByPlayer,
    .transactionUuid = uuid,
    .cryptoWallet    = request.cardHolderName(),
    .bonusesUpdated  = false,
  };

  // TODO(billing): the request row names no payment method even when payment_method_id chose one; kept.
  // Today: WithdrawalAPI.cpp:779-783.
  const boxpp::ServiceResult<PaymentTransactionData> requested =
    recordWithdrawalRequest(getStorage(), getSettings(), uuid, player, moneyConfig, amount, pspId, std::nullopt, storedRequest, notice);

  if (!requested.ok())
  {
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(as400Or503(*requested.error));
  }

  if (const std::optional<boxpp::ServiceError> refused = settleWithdrawalRequest(getStorage(), *requested.value, availableCents))
  {
    return boxpp::ServiceResult<WithdrawalStarted>::ofError(as400Or503(*refused));
  }

  return boxpp::ServiceResult<WithdrawalStarted>::of(billing::expectValid(WithdrawalStartedValidator::create({
                                                                            .id   = requested.value->id(),
                                                                            .uuid = uuid,
                                                                          }),
                                                                          "WithdrawalStarted"));
}

bool BillingService::usesIbanRequisite(const billing_api::PspId psp) noexcept
{
  // Today's PspTools::usesIbanRequisite (engine/src/PaymentProvider.cpp:82-85).
  return psp == billing_api::PspId::PayplaceIban;
}

boxpp::ServiceResult<WithdrawalRequest>
BillingService::getWithdrawalRequestToKeep(const WithdrawalRequest& request, const std::string& cardNumber, const std::string& iban) noexcept
{
  WithdrawalRequest::Fields fields = request.fields();
  // TODO(billing): the full card number (and IBAN) is kept in the request column, as today: the payout
  // (Internal's manual transfer, PayplaceCard) reads it back from there, so masking it here (the porting
  // guide's PAN rule) would break the payout; needs a vault or a token first (bug B21). Today:
  // WithdrawalAPI.cpp:729-734.
  fields.cardNumber                                 = cardNumber.empty() ? std::nullopt : std::optional<std::string>(cardNumber);
  fields.iban                                       = iban.empty() ? std::nullopt : billing_api::PaymentAccount::create(iban).value;
  const boxpp::CreateResult<WithdrawalRequest> made = WithdrawalRequestValidator::create(fields);
  if (!made.model)
  {
    return boxpp::ServiceResult<WithdrawalRequest>::ofError(billing::internal("the withdrawal request breaks its model: " + made.error.value_or("")));
  }

  return boxpp::ServiceResult<WithdrawalRequest>::of(*made.model);
}

boxpp::ServiceResult<std::optional<std::string>>
BillingService::getMethodRequisite(const billing::BillingStorage& storage, const billing_api::PlayerId& player, const WithdrawalRequest& request) noexcept
{
  if (!request.paymentMethodId())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::of(std::nullopt);
  }

  const billing_api::PlayerPaymentMethodId& paymentMethodId                        = *request.paymentMethodId();
  const boxpp::StorageResult<std::optional<PlayerPaymentMethodData>> paymentMethod = storage.getPaymentMethod(paymentMethodId);
  if (!paymentMethod.ok())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(boxpp::asServiceError(boxpp::errorOf(paymentMethod)));
  }

  const billing_api::WithdrawalErrorCode code = billing_api::WithdrawalErrorCode::WithdrawalInvalidPaymentMethodId;
  if (!*paymentMethod.value || (*paymentMethod.value)->playerId() != player)
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(billing::badRequest(code, "payment method not found for this player"));
  }

  const PlayerPaymentMethodData& found = **paymentMethod.value;
  if (found.pspId() != request.pspId())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(billing::badRequest(code, "payment method's provider does not match \"psp_id\""));
  }

  if (!found.paymentAccount() || found.paymentAccount()->value().empty())
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(billing::badRequest(code, "payment method has no stored requisite"));
  }

  // The stored requisite goes to the provider as is, so it must be a full account, not a "prefix+suffix" mask.
  if (found.paymentAccount()->value().find('+') != std::string::npos)
  {
    return boxpp::ServiceResult<std::optional<std::string>>::ofError(
      billing::badRequest(code, "payment method has no full stored requisite, please provide it explicitly"));
  }

  return boxpp::ServiceResult<std::optional<std::string>>::of(std::string(found.paymentAccount()->value()));
}
