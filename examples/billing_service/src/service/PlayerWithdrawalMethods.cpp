#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/WithdrawalMethodValidator.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/MandatoryMethods.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

boxpp::ServiceResult<std::vector<WithdrawalMethod>>
BillingService::getMandatoryMethods(billing::BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> playerRows = tx.getPlayerRows(
    player,
    {billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider, billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider},
    std::nullopt);

  if (!playerRows.ok())
  {
    return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(boxpp::errorOf(playerRows));
  }

  std::vector<PaymentTransactionData> rows = *playerRows.value;
  std::sort(rows.begin(),
            rows.end(),
            [](const PaymentTransactionData& left, const PaymentTransactionData& right)
            {
              return left.id().value() < right.id().value();
            });

  // TODO(billing): today the join is on the method alone, so a row pointing at another player's method
  // (the Test webhook's hard-coded method 1) joins too; so it does here (each method read by its id).
  std::map<std::int64_t, std::string> dataByMethod;
  for (const PaymentTransactionData& row : rows)
  {
    if (!row.player_payment_method_id() || dataByMethod.count(row.player_payment_method_id()->value()) != 0)
    {
      continue;
    }

    const boxpp::StorageResult<std::optional<PlayerPaymentMethodData>> paymentMethod = tx.getPaymentMethod(*row.player_payment_method_id());
    if (!paymentMethod.ok())
    {
      return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(boxpp::errorOf(paymentMethod));
    }

    if (*paymentMethod.value)
    {
      dataByMethod.emplace(row.player_payment_method_id()->value(), (*paymentMethod.value)->data().value());
    }
  }

  return billing::withdrawals::getMandatoryMethods(rows, dataByMethod, moneyConfig);
}

boxpp::ServiceResult<std::vector<WithdrawalMethod>>
BillingService::getDepositMethods(billing::BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig, std::int64_t remaining) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> deposits =
    tx.getPlayerRows(player, {billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider}, std::nullopt);

  if (!deposits.ok())
  {
    return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(boxpp::errorOf(deposits));
  }

  const boxpp::StorageResult<std::vector<PlayerPaymentMethodData>> paymentMethods = tx.getPaymentMethods(player);
  if (!paymentMethods.ok())
  {
    return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(boxpp::errorOf(paymentMethods));
  }

  const std::optional<billing_api::CentsOrZero> amount = billing_api::CentsOrZero::create(remaining).value;
  if (!amount)
  {
    return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::of({});
  }

  const boxpp::CreateResult<FundsOrZero> funds = FundsOrZeroValidator::create({
    .money_type_id = moneyConfig.money_type_id(),
    .currency_id   = moneyConfig.currency_id(),
    .amount        = *amount,
  });

  if (!funds.model)
  {
    return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(billing::internal("withdrawal funds: " + funds.error.value_or("")));
  }

  // TODO(billing): today the deposits are filtered by the method's owner, not the row's player; the two
  // are the same player but for the Test webhook's hard-coded method. Today: WithdrawalAPI.cpp:2731-2735.
  std::vector<WithdrawalMethod> offered;
  std::vector<PaymentTransactionData> oldestFirst = *deposits.value;
  std::reverse(oldestFirst.begin(), oldestFirst.end());
  for (const PaymentTransactionData& deposit : oldestFirst)
  {
    if (!deposit.player_payment_method_id())
    {
      continue;
    }

    const std::vector<PlayerPaymentMethodData>::const_iterator method = std::find_if(paymentMethods.value->begin(),
                                                                                     paymentMethods.value->end(),
                                                                                     [&deposit](const PlayerPaymentMethodData& candidate)
                                                                                     {
                                                                                       return candidate.id() == *deposit.player_payment_method_id();
                                                                                     });

    if (method == paymentMethods.value->end())
    {
      continue;
    }

    const boxpp::CreateResult<WithdrawalMethod> made = WithdrawalMethodValidator::create({
      .deposit_id               = deposit.id(),
      .player_payment_method_id = method->id(),
      .psp_id                   = deposit.psp_id(),
      .account                  = method->data().value(),
      .funds                    = *funds.model,
    });

    if (!made.model)
    {
      return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(
        billing::internal("a withdrawal method breaks its model: " + made.error.value_or("")));
    }

    offered.push_back(*made.model);
  }

  return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::of(std::move(offered));
}
