#include "billing/deposits/DepositLimitCheck.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/deposits/DepositLimits.hpp"
#include "billing/deposits/GlobalLimitUsage.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/transactions/TransactionTypeSets.hpp"
#include "generated/cpp/models/MoneyConfigValidator.hpp"

#include <cstdint>
#include <optional>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::deposits
{

boxpp::Outcome<DepositLimitVerdict> checkDepositLimits(BillingTx& tx,
                                                       const BillingSettings& settings,
                                                       const billing_api::PlayerId& player,
                                                       const DepositRequest& request,
                                                       const BillingPlayerProfile& profile,
                                                       const LimitCheckAnswer& account,
                                                       std::chrono::system_clock::time_point now) noexcept
{
  const Funds& requested                                        = request.funds();
  const boxpp::StorageResult<std::optional<PspHintsData>> hints = tx.hints(request.psp_id(), requested.currency_id());
  if (!hints.ok())
  {
    return boxpp::Outcome<DepositLimitVerdict>::fail(boxpp::failureOf(hints));
  }

  // TODO(billing): today two SUM queries (BS:252-285); here the player's deposit rows are read and summed.
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = tx.playerRows(player, transactions::depositTypes(), std::nullopt);
  if (!rows.ok())
  {
    return boxpp::Outcome<DepositLimitVerdict>::fail(boxpp::failureOf(rows));
  }

  const MoneyConfig moneyConfig      = expectValid(MoneyConfigValidator::create({
                                                     .money_type_id = requested.money_type_id(),
                                                     .currency_id   = requested.currency_id(),
                                              }),
                                              "MoneyConfig");
  const GlobalLimitUsageData daily   = globalLimitUsage(*rows.value, moneyConfig, now - windowLength(billing_api::GlobalLimitWindow::Daily));
  const GlobalLimitUsageData weekly  = globalLimitUsage(*rows.value, moneyConfig, now - windowLength(billing_api::GlobalLimitWindow::Weekly));
  const GlobalLimitUsageData monthly = globalLimitUsage(*rows.value, moneyConfig, now - windowLength(billing_api::GlobalLimitWindow::Monthly));
  const std::int64_t amount          = requested.amount().value();
  return boxpp::Outcome<DepositLimitVerdict>::of(decideDepositLimits(amount,
                                                                     accountLimit(account),
                                                                     trafficMinimumLimit(profile.min_deposit(), requested),
                                                                     pspLimit(*hints.value, amount),
                                                                     globalDepositLimit(settings.global_deposit_limits(), daily, weekly, monthly, amount)));
}

} // namespace billing::deposits
