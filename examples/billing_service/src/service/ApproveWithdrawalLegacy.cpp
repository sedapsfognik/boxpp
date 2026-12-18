#include "billing/payments/Recorder.hpp"
#include "billing/players/PlayerDirectory.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/core/WithdrawalContextValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/RealIpRule.hpp"
#include "logic/withdrawals/Transitions.hpp"
#include "logic/withdrawals/WithdrawalRows.hpp"
#include "psps/PspIntegration.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <nlohmann/json.hpp>

// Today's legacy approval (approveWithdrawalByPrm V1, WithdrawalAPI.cpp:1060-1234): the approver's IP rule, the payment
// locked, the approval row (no fee), then the payout for InterKassa and Test only (InternalCrypto stops at the
// approval). A refusal answers 400, a failed payout 502, a database or a service that failed 503.

boxpp::ServiceResult<PspAnswer> BillingService::approveWithdrawalLegacy(const WithdrawalApprove& request) noexcept
{
  if (const std::optional<boxpp::ServiceError> noIp = billing::withdrawals::checkRealIp(getSettings(), request.customerIp()))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(as400Or502Or503(*noIp));
  }

  const boxpp::Uuid& withdrawalRequestUuid = request.withdrawalRequestUuid();
  const std::string response               = request.comment() ? std::string(request.comment()->value()) : std::string();

  const boxpp::ServiceResult<PspAnswer> paid = getStorage().write<PspAnswer>(
    [this, &request, &withdrawalRequestUuid, &response](billing::BillingTx& tx) -> boxpp::ServiceResult<PspAnswer>
    {
      const boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowLocked = tx.getLatestRowLocked(withdrawalRequestUuid);
      if (!latestRowLocked.ok())
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::asServiceError(boxpp::errorOf(latestRowLocked)));
      }

      if (!*latestRowLocked.value)
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(
          billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      if (const std::optional<boxpp::ServiceError> refused =
            billing::withdrawals::checkTransition(billing_api::TransactionType::WithdrawalApprovedByPrm, *latestRowLocked.value))
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(*refused);
      }

      const boxpp::StorageResult<std::optional<PaymentTransactionData>> original =
        tx.getFirstRowOfType(withdrawalRequestUuid, billing_api::TransactionType::WithdrawalRequestedByPlayer);

      if (!original.ok())
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(boxpp::asServiceError(boxpp::errorOf(original)));
      }

      if (!*original.value)
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(
          billing::badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "original withdrawal request not found"));
      }

      // TODO(billing): the legacy approval row has no fee (V2 copies the latest row's); kept. Today:
      // WithdrawalAPI.cpp:1094-1098.
      const boxpp::ServiceResult<NewPaymentTransactionData> row =
        billing::withdrawals::getDecisionRow(**latestRowLocked.value, billing_api::TransactionType::WithdrawalApprovedByPrm, 0, 0, response);

      if (!row.ok())
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(*row.error);
      }

      const boxpp::ServiceResult<PaymentTransactionData> approval = billing::payments::record(tx, getSettings(), *row.value);
      if (!approval.ok())
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(*approval.error);
      }

      return payOutLegacy(tx, getPlayers(), getIntegrations(), *approval.value, **original.value, request);
    });

  return answered(paid, as400Or502Or503);
}

boxpp::ServiceResult<WithdrawalRequest> BillingService::getLegacyRequestOfRow(const PaymentTransactionData& original,
                                                                              const std::optional<billing_api::IpAddress>& approverIp) noexcept
{
  const std::optional<billing_api::PositiveCents> amount = billing_api::PositiveCents::create(original.amount().value()).value;
  if (!amount)
  {
    return boxpp::ServiceResult<WithdrawalRequest>::ofError(billing::internal("withdrawal " + original.uuid().value() + ": its amount is not positive"));
  }

  const Funds funds = billing::expectValid(FundsValidator::create({
                                             .moneyTypeId = original.moneyTypeId(),
                                             .currencyId  = original.currencyId(),
                                             .amount      = *amount,
                                           }),
                                           "Funds");

  const boxpp::CreateResult<WithdrawalRequest> made = WithdrawalRequestValidator::create({
    .funds           = funds,
    .pspId           = original.pspId(),
    .paymentMethodId = original.playerPaymentMethodId(),
    .customerIp      = approverIp,
  });

  if (!made.model)
  {
    return boxpp::ServiceResult<WithdrawalRequest>::ofError(billing::internal("the payout request breaks its model: " + made.error.value_or("")));
  }

  return boxpp::ServiceResult<WithdrawalRequest>::of(*made.model);
}

bool BillingService::isEmptyPspAnswer(const PspAnswer& answer) noexcept
{
  const nlohmann::json parsed = nlohmann::json::parse(answer.answer(), nullptr, false);
  return parsed.is_discarded() || parsed.empty();
}

boxpp::ServiceResult<PspAnswer> BillingService::payOutLegacy(billing::BillingTx& tx,
                                                             const billing::PlayerDirectory& players,
                                                             const billing::PspIntegrations& integrations,
                                                             const PaymentTransactionData& approval,
                                                             const PaymentTransactionData& original,
                                                             const WithdrawalApprove& request) noexcept
{
  const billing_api::PspId pspId = original.pspId();
  if (pspId == billing_api::PspId::InternalCrypto)
  {
    // TODO(billing): the legacy approval of InternalCrypto records the approval and stops: no payout rows,
    // the money stays pending until someone cancels it (bug B15); kept. Today: WithdrawalAPI.cpp:1190-1195.
    return boxpp::ServiceResult<PspAnswer>::of(billing::expectValid(PspAnswerValidator::create(std::string("{}")), "PspAnswer"));
  }

  billing::PspIntegration* const integration =
    pspId == billing_api::PspId::InterKassa || pspId == billing_api::PspId::Test ? billing::PspIntegration::find(integrations, pspId) : nullptr;

  if (!integration)
  {
    // TODO(billing): today a std::logic_error, a 500 after the rollback; here Internal (503).
    return boxpp::ServiceResult<PspAnswer>::ofError(billing::internal("no such payment provider [" + std::to_string(billing_api::toInt(pspId)) +
                                                                      "] available for transaction id: " + std::to_string(original.id().value())));
  }

  // TODO(billing): the legacy InterKassa payout gets the approver's IP, not the player's (V2 sends the
  // player's); kept. Today: WithdrawalAPI.cpp:1146.
  const boxpp::ServiceResult<WithdrawalRequest> legacyRequestOfRow = getLegacyRequestOfRow(original, request.customerIp());
  if (!legacyRequestOfRow.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*legacyRequestOfRow.error);
  }

  // TODO(billing): review — changed from today: the context carries account_service's profile, so the
  // legacy approval waits for account_service too (today it read nothing about the player).
  const boxpp::ServiceResult<BillingPlayerProfile> profile = players.getProfile(original.playerId());
  if (!profile.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*profile.error);
  }

  const boxpp::CreateResult<WithdrawalContext> context = WithdrawalContextValidator::create({
    .request                   = *legacyRequestOfRow.value,
    .originalRow               = original,
    .approvalRow               = approval,
    .profile                   = *profile.value,
    .customerIp                = request.customerIp(),
    .failFundsConversion       = request.failFundsConversion(),
    .failWithdrawalPreparation = request.failWithdrawalPreparation(),
  });

  if (!context.model)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(billing::internal("a WithdrawalContext breaks its model: " + context.error.value_or("")));
  }

  const boxpp::ServiceResult<PspAnswer> answer = integration->requestWithdrawal(tx, *context.model);
  if (answer.ok() && pspId == billing_api::PspId::InterKassa && isEmptyPspAnswer(*answer.value))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(billing::badGateway("empty withdrawal response from payment provider"));
  }

  return answer;
}
