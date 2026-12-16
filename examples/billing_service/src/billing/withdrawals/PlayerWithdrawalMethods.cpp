#include "billing/withdrawals/PlayerWithdrawalMethods.hpp"

#include "billing/core/Failures.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/MandatoryMethods.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/WithdrawalMethodValidator.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace billing::withdrawals
{

boxpp::Outcome<std::vector<WithdrawalMethod>> loadMandatoryMethods(BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) noexcept
{
  const boxpp::Outcome<std::vector<PaymentTransactionData>> newestFirst = boxpp::Outcome<std::vector<PaymentTransactionData>>::of(tx.playerRows(
    player,
    {billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider, billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider},
    std::nullopt));
  if (!newestFirst.ok())
  {
    return boxpp::Outcome<std::vector<WithdrawalMethod>>::fail(*newestFirst.failure);
  }

  std::vector<PaymentTransactionData> rows = *newestFirst.value;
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

    const boxpp::Outcome<std::optional<PlayerPaymentMethodData>> method =
      boxpp::Outcome<std::optional<PlayerPaymentMethodData>>::of(tx.paymentMethod(*row.player_payment_method_id()));
    if (!method.ok())
    {
      return boxpp::Outcome<std::vector<WithdrawalMethod>>::fail(*method.failure);
    }

    if (*method.value)
    {
      dataByMethod.emplace(row.player_payment_method_id()->value(), (*method.value)->data().value());
    }
  }

  return mandatoryMethods(rows, dataByMethod, moneyConfig);
}

boxpp::Outcome<std::vector<WithdrawalMethod>>
loadDepositMethods(BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig, std::int64_t remaining) noexcept
{
  const boxpp::Outcome<std::vector<PaymentTransactionData>> deposits = boxpp::Outcome<std::vector<PaymentTransactionData>>::of(
    tx.playerRows(player, {billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider}, std::nullopt));
  if (!deposits.ok())
  {
    return boxpp::Outcome<std::vector<WithdrawalMethod>>::fail(*deposits.failure);
  }

  const boxpp::Outcome<std::vector<PlayerPaymentMethodData>> methods = boxpp::Outcome<std::vector<PlayerPaymentMethodData>>::of(tx.paymentMethods(player));
  if (!methods.ok())
  {
    return boxpp::Outcome<std::vector<WithdrawalMethod>>::fail(*methods.failure);
  }

  const std::optional<billing_api::CentsOrZero> amount = billing_api::CentsOrZero::create(remaining).value;
  if (!amount)
  {
    return boxpp::Outcome<std::vector<WithdrawalMethod>>::of({});
  }

  const boxpp::CreateResult<FundsOrZero> funds = FundsOrZeroValidator::create({
    .money_type_id = moneyConfig.money_type_id(),
    .currency_id   = moneyConfig.currency_id(),
    .amount        = *amount,
  });
  if (!funds.model)
  {
    return boxpp::Outcome<std::vector<WithdrawalMethod>>::fail(internal("withdrawal funds: " + funds.error.value_or("")));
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

    const std::vector<PlayerPaymentMethodData>::const_iterator method = std::find_if(methods.value->begin(),
                                                                                     methods.value->end(),
                                                                                     [&deposit](const PlayerPaymentMethodData& candidate)
                                                                                     {
                                                                                       return candidate.id() == *deposit.player_payment_method_id();
                                                                                     });
    if (method == methods.value->end())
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
      return boxpp::Outcome<std::vector<WithdrawalMethod>>::fail(internal("a withdrawal method breaks its model: " + made.error.value_or("")));
    }

    offered.push_back(*made.model);
  }

  return boxpp::Outcome<std::vector<WithdrawalMethod>>::of(std::move(offered));
}

} // namespace billing::withdrawals
