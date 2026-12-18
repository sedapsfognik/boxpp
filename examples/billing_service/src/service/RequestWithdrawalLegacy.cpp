#include "generated/cpp/enums/WithdrawalErrorCodeConversions.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/MoneyConfigValidator.hpp"
#include "generated/cpp/models/WithdrawalMethodValidator.hpp"
#include "generated/cpp/models/WithdrawalStartedValidator.hpp"
#include "generated/cpp/models/WithdrawalsStartedValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestV1Validator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ModelJson.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/MandatoryMethods.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/UuidGeneration.hpp>

// Today's POST /public/withdrawal (V1, WithdrawalAPI.cpp:420-618): the player's mandatory methods first (the
// deposits' providers, by account), the rest to the method the player named; each method a withdrawal whose
// hold goes to the ledger with its row. A refusal answers 400, a database or a service that failed 503.

boxpp::ServiceResult<WithdrawalsStarted> BillingService::requestWithdrawalLegacy(const billing_api::PlayerId& player,
                                                                                 const WithdrawalRequestV1& request) noexcept
{
  // TODO(billing): review — changed from today: the player comes from the path (today the JWT).
  // TODO(billing): today invalid funds answered 400 FundsExtractionFailed, an amount <= 0 400 code 6
  // (DepositErrorCode::ZeroFundsAmount) and an unknown provider 400 code 5 (DepositErrorCode::
  // InvalidPaymentProviderId); here boxpp refuses such a body (400, no code). psp_id is
  // validated and not used, as today. Today: WithdrawalAPI.cpp:427-443.
  const std::int64_t amount = request.funds().amount().value();

  const MoneyConfig moneyConfig = billing::expectValid(MoneyConfigValidator::create({
                                                         .moneyTypeId = request.funds().moneyTypeId(),
                                                         .currencyId  = request.funds().currencyId(),
                                                       }),
                                                       "MoneyConfig");

  const boxpp::ServiceResult<billing_api::Cents> availableBalance = getLedger().getAvailableBalance(player, moneyConfig);
  if (!availableBalance.ok())
  {
    return boxpp::ServiceResult<WithdrawalsStarted>::ofError(as400Or503(*availableBalance.error));
  }

  const boxpp::ServiceResult<BillingPlayerProfile> profile = getPlayers().getProfile(player);
  if (!profile.ok())
  {
    return boxpp::ServiceResult<WithdrawalsStarted>::ofError(as400Or503(*profile.error));
  }

  const boxpp::ServiceResult<std::vector<WithdrawalMethod>> withdrawalMethodsFor = getWithdrawalMethodsFor(getStorage(), player, request, moneyConfig, amount);
  if (!withdrawalMethodsFor.ok())
  {
    return boxpp::ServiceResult<WithdrawalsStarted>::ofError(as400Or503(*withdrawalMethodsFor.error));
  }

  // TODO(billing): the full request body is kept on each row, as today (V1 keeps no requisite).
  const std::string storedRequest   = billing::getJson<WithdrawalRequestV1, WithdrawalRequestV1Validator>(request);
  const std::int64_t availableCents = availableBalance.value->value();

  // Each method's provider limits; the first refusal is recorded and answered.
  for (const WithdrawalMethod& method : *withdrawalMethodsFor.value)
  {
    const std::int64_t methodAmount = method.funds().amount().value();
    const billing_api::PspId pspId  = method.pspId();

    const boxpp::ServiceResult<WithdrawalLimitVerdict> verdict = getStorage().read<WithdrawalLimitVerdict>(
      [this, &profile, availableCents, &moneyConfig, methodAmount, pspId](billing::BillingTx& tx)
      {
        return checkWithdrawalLimits(getPlayers(), getSettings(), tx, *profile.value, availableCents, moneyConfig, methodAmount, pspId, std::string());
      });

    if (!verdict.ok())
    {
      return boxpp::ServiceResult<WithdrawalsStarted>::ofError(as400Or503(*verdict.error));
    }

    if (verdict.value->corrected().value() >= methodAmount)
    {
      continue;
    }

    const std::string description = "request failed due to a payment provider withdrawal limit -> requested: " + std::to_string(methodAmount) +
                                    ", allowed: " + std::to_string(verdict.value->corrected().value());

    // TODO(billing): the failure row's amount is the whole request's, not the refused method's; kept.
    // Today: WithdrawalAPI.cpp:539-555.
    const boxpp::ServiceResult<PaymentTransactionData> failed =
      recordWithdrawalLimitFailure(getStorage(), getSettings(), player, moneyConfig, amount, pspId, method.playerPaymentMethodId(), storedRequest, description);

    if (!failed.ok())
    {
      return boxpp::ServiceResult<WithdrawalsStarted>::ofError(as400Or503(*failed.error));
    }

    // TODO(boxpp): today's 400 also carries "withdrawals_info": [{id, uuid}] of the failure row; boxpp's
    // Error has only `error` and `code`. Today: WithdrawalAPI.cpp:562-567.
    const std::optional<billing_api::WithdrawalErrorCode> errorCode = verdict.value->errorCode();
    return boxpp::ServiceResult<WithdrawalsStarted>::ofError(
      as400Or503(errorCode ? billing::badRequest(*errorCode, description) : billing::badRequest(description)));
  }

  std::vector<WithdrawalStarted> started;
  const bool single = withdrawalMethodsFor.value->size() == 1;
  for (const WithdrawalMethod& method : *withdrawalMethodsFor.value)
  {
    const boxpp::Uuid uuid = boxpp::generateUuid();

    // TODO(billing): today's notice names no withdrawal (an empty uuid: the outer pair is never assigned),
    // and is sent only when the request made one withdrawal (with more, the second commit throws first);
    // kept. Today: WithdrawalAPI.cpp:519, 608-609.
    const std::optional<BalanceUpdated::Fields> notice = single ? std::optional<BalanceUpdated::Fields>(BalanceUpdated::Fields{
                                                                    .playerId        = player,
                                                                    .reason          = billing_api::UpdateBalanceReason::WithdrawalRequestByPlayer,
                                                                    .transactionUuid = std::nullopt,
                                                                    .bonusesUpdated  = false,
                                                                  })
                                                                : std::nullopt;

    const boxpp::ServiceResult<PaymentTransactionData> requested = recordWithdrawalRequest(getStorage(),
                                                                                           getSettings(),
                                                                                           uuid,
                                                                                           player,
                                                                                           moneyConfig,
                                                                                           method.funds().amount().value(),
                                                                                           method.pspId(),
                                                                                           method.playerPaymentMethodId(),
                                                                                           storedRequest,
                                                                                           notice);

    if (!requested.ok())
    {
      return boxpp::ServiceResult<WithdrawalsStarted>::ofError(as400Or503(*requested.error));
    }

    if (const std::optional<boxpp::ServiceError> refused = settleWithdrawalRequest(getStorage(), *requested.value, availableCents))
    {
      return boxpp::ServiceResult<WithdrawalsStarted>::ofError(as400Or503(*refused));
    }

    if (!started.empty())
    {
      // TODO(billing): today the transaction is committed inside the loop: the second withdrawal is written
      // outside any transaction and its commit throws, so the player gets a 500 with two withdrawals made
      // and the rest never written (bug B5); kept. Today: WithdrawalAPI.cpp:573-606.
      return boxpp::ServiceResult<WithdrawalsStarted>::ofError(as400Or503(billing::internal("MySQL: Cannot commit a finished or failed transaction")));
    }

    started.push_back(billing::expectValid(WithdrawalStartedValidator::create({
                                             .id   = requested.value->id(),
                                             .uuid = uuid,
                                           }),
                                           "WithdrawalStarted"));
  }

  return boxpp::ServiceResult<WithdrawalsStarted>::of(
    billing::expectValid(WithdrawalsStartedValidator::create({.withdrawalsInfo = started}), "WithdrawalsStarted"));
}

boxpp::ServiceResult<WithdrawalMethod> BillingService::getChosenWithdrawalMethod(const billing::BillingStorage& storage,
                                                                                 const billing_api::PlayerId& player,
                                                                                 const WithdrawalRequestV1& request,
                                                                                 const MoneyConfig& moneyConfig,
                                                                                 std::int64_t remaining) noexcept
{
  // TODO(billing): today's codes here are GlobalWithdrawalLimitError (6) for a missing or foreign method;
  // kept. Today: WithdrawalAPI.cpp:456-468.
  if (!request.withdrawalMethodId())
  {
    return boxpp::ServiceResult<WithdrawalMethod>::ofError(
      billing::badRequest(billing_api::WithdrawalErrorCode::GlobalWithdrawalLimitError, "missed field \"withdrawal_method_id\""));
  }

  const billing_api::PlayerPaymentMethodId& withdrawalMethodId = *request.withdrawalMethodId();

  const auto paymentMethod = OR_400(storage.getPaymentMethod(withdrawalMethodId),
                                    billing_api::WithdrawalErrorCode::GlobalWithdrawalLimitError,
                                    "requested payment method and offered by the system differ");

  if (paymentMethod.playerId() != player)
  {
    return boxpp::ServiceResult<WithdrawalMethod>::ofError(
      billing::badRequest(billing_api::WithdrawalErrorCode::GlobalWithdrawalLimitError, "requested payment method and offered by the system differ"));
  }

  const std::optional<billing_api::CentsOrZero> amount = billing_api::CentsOrZero::create(remaining).value;
  if (!amount)
  {
    return boxpp::ServiceResult<WithdrawalMethod>::ofError(billing::internal("the remaining amount is negative"));
  }

  const FundsOrZero funds = billing::expectValid(FundsOrZeroValidator::create({
                                                   .moneyTypeId = moneyConfig.moneyTypeId(),
                                                   .currencyId  = moneyConfig.currencyId(),
                                                   .amount      = *amount,
                                                 }),
                                                 "FundsOrZero");

  const boxpp::CreateResult<WithdrawalMethod> made = WithdrawalMethodValidator::create({
    .depositId             = std::nullopt,
    .playerPaymentMethodId = paymentMethod.id(),
    .pspId                 = paymentMethod.pspId(),
    .account               = paymentMethod.data().value(),
    .funds                 = funds,
  });

  if (!made.model)
  {
    return boxpp::ServiceResult<WithdrawalMethod>::ofError(billing::internal("a withdrawal method breaks its model: " + made.error.value_or("")));
  }

  return boxpp::ServiceResult<WithdrawalMethod>::of(*made.model);
}

boxpp::ServiceResult<std::vector<WithdrawalMethod>> BillingService::getWithdrawalMethodsFor(const billing::BillingStorage& storage,
                                                                                            const billing_api::PlayerId& player,
                                                                                            const WithdrawalRequestV1& request,
                                                                                            const MoneyConfig& moneyConfig,
                                                                                            std::int64_t amount) noexcept
{
  const boxpp::ServiceResult<std::vector<WithdrawalMethod>> mandatory = storage.read<std::vector<WithdrawalMethod>>(
    [&player, &moneyConfig](billing::BillingTx& tx)
    {
      return getMandatoryMethods(tx, player, moneyConfig);
    });

  if (!mandatory.ok())
  {
    return mandatory;
  }

  const std::int64_t remaining = billing::withdrawals::getRemainingAmount(*mandatory.value, amount);
  if (remaining <= 0)
  {
    return billing::withdrawals::compressByAccount(billing::withdrawals::coverAmount(*mandatory.value, amount));
  }

  const boxpp::ServiceResult<WithdrawalMethod> chosenWithdrawalMethod = getChosenWithdrawalMethod(storage, player, request, moneyConfig, remaining);
  if (!chosenWithdrawalMethod.ok())
  {
    return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(*chosenWithdrawalMethod.error);
  }

  std::vector<WithdrawalMethod> methods = *mandatory.value;
  methods.push_back(*chosenWithdrawalMethod.value);
  return billing::withdrawals::compressByAccount(methods);
}
