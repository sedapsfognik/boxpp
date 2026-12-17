#include "billing/withdrawals/WithdrawalHintsFlow.hpp"

#include "billing/withdrawals/LimitRules.hpp"
#include "billing/withdrawals/MandatoryMethods.hpp"
#include "billing/withdrawals/PlayerWithdrawalMethods.hpp"
#include "billing/withdrawals/WithdrawalLimits.hpp"
#include "generated/cpp/models/ClearedMethodValidator.hpp"
#include "generated/cpp/models/InadmissibleMethodValidator.hpp"
#include "generated/cpp/models/MoneyConfigValidator.hpp"
#include "generated/cpp/models/WithdrawalHintsValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "service/BillingService.hpp"

#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace billing::withdrawals
{

namespace
{

InadmissibleMethod inadmissibleOf(const WithdrawalMethod& method, const WithdrawalLimitVerdict& verdict) noexcept
{
  return expectValid(InadmissibleMethodValidator::create({
                       .id      = method.player_payment_method_id(),
                       .account = method.account(),
                       .limit   = verdict.crossed_limit(),
                       .psp_id  = method.psp_id(),
                     }),
                     "InadmissibleMethod");
}

// Splits `methods` into those the limits allow (returned) and those they refuse (appended to
// `inadmissible`); a method with the method id `kept` is always allowed.
boxpp::ServiceResult<std::vector<WithdrawalMethod>> admissible(const BillingService& billing,
                                                               BillingTx& tx,
                                                               const BillingPlayerProfile& profile,
                                                               std::int64_t available,
                                                               const MoneyConfig& moneyConfig,
                                                               const std::vector<WithdrawalMethod>& methods,
                                                               const std::optional<billing_api::PlayerPaymentMethodId>& kept,
                                                               std::vector<InadmissibleMethod>& inadmissible) noexcept
{
  std::vector<WithdrawalMethod> allowed;
  for (const WithdrawalMethod& method : methods)
  {
    if (kept && *kept == method.player_payment_method_id())
    {
      allowed.push_back(method);
      continue;
    }

    const std::int64_t amount = method.funds().amount().value();
    const boxpp::ServiceResult<WithdrawalLimitVerdict> verdict =
      checkWithdrawalLimits(billing, tx, profile, available, moneyConfig, amount, method.psp_id(), std::string());
    if (!verdict.ok())
    {
      return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(*verdict.error);
    }

    if (verdict.value->corrected().value() < amount)
    {
      inadmissible.push_back(inadmissibleOf(method, *verdict.value));
      continue;
    }

    allowed.push_back(method);
  }

  return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::of(std::move(allowed));
}

boxpp::ServiceResult<WithdrawalHints> hintsOf(const BillingService& billing,
                                              BillingTx& tx,
                                              const BillingPlayerProfile& profile,
                                              std::int64_t available,
                                              const MoneyConfig& moneyConfig,
                                              std::int64_t amount) noexcept
{
  const billing_api::PlayerId& player                               = profile.player_id();
  const boxpp::ServiceResult<std::vector<GlobalWindowUsage>> usages = globalWithdrawalUsage(billing.settings(), tx, player, moneyConfig);
  if (!usages.ok())
  {
    return boxpp::ServiceResult<WithdrawalHints>::ofError(*usages.error);
  }

  const GlobalAllowance allowance = allowedByGlobalLimits(*usages.value);
  if (amount > allowance.allowed().value())
  {
    return boxpp::ServiceResult<WithdrawalHints>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::GlobalWithdrawalLimitError, "failed due to global withdrawal limit exceeded"));
  }

  const boxpp::ServiceResult<std::vector<WithdrawalMethod>> loaded = loadMandatoryMethods(tx, player, moneyConfig);
  if (!loaded.ok())
  {
    return boxpp::ServiceResult<WithdrawalHints>::ofError(*loaded.error);
  }

  const boxpp::ServiceResult<std::vector<WithdrawalMethod>> mandatory = withParsedAccounts(*loaded.value);
  if (!mandatory.ok())
  {
    return boxpp::ServiceResult<WithdrawalHints>::ofError(*mandatory.error);
  }

  std::vector<InadmissibleMethod> inadmissibleMandatory;
  std::vector<InadmissibleMethod> inadmissibleOptional;
  std::vector<ClearedMethod> cleared;
  std::vector<WithdrawalMethod> offered = *mandatory.value;
  const std::int64_t remaining          = remainingAmount(*mandatory.value, amount);
  const WithdrawalMethod* lastMandatory = boxpp::lastOf(*mandatory.value);
  if (lastMandatory && remaining > 0)
  {
    // The rest may go to any method the player deposited with; the last mandatory one always takes it.
    const boxpp::ServiceResult<std::vector<WithdrawalMethod>> deposits = loadDepositMethods(tx, player, moneyConfig, remaining);
    if (!deposits.ok())
    {
      return boxpp::ServiceResult<WithdrawalHints>::ofError(*deposits.error);
    }

    const boxpp::ServiceResult<std::vector<WithdrawalMethod>> optional = withParsedAccounts(*deposits.value);
    if (!optional.ok())
    {
      return boxpp::ServiceResult<WithdrawalHints>::ofError(*optional.error);
    }

    const boxpp::ServiceResult<std::vector<WithdrawalMethod>> allowed =
      admissible(billing, tx, profile, available, moneyConfig, *optional.value, lastMandatory->player_payment_method_id(), inadmissibleOptional);
    if (!allowed.ok())
    {
      return boxpp::ServiceResult<WithdrawalHints>::ofError(*allowed.error);
    }

    for (const WithdrawalMethod& method : *allowed.value)
    {
      cleared.push_back(expectValid(ClearedMethodValidator::create({
                                      .id      = method.player_payment_method_id(),
                                      .account = method.account(),
                                    }),
                                    "ClearedMethod"));
    }
  }
  else
  {
    // Amount 0 asks for the most the global limits allow.
    const std::int64_t wanted = amount == 0 ? allowance.allowed().value() : amount;
    const boxpp::ServiceResult<std::vector<WithdrawalMethod>> allowed =
      admissible(billing, tx, profile, available, moneyConfig, coverAmount(*mandatory.value, wanted), std::nullopt, inadmissibleMandatory);
    if (!allowed.ok())
    {
      return boxpp::ServiceResult<WithdrawalHints>::ofError(*allowed.error);
    }

    offered = *allowed.value;
  }

  // TODO(billing): today `cleared_withdrawal_methods` is in the answer only when optional methods were
  // looked for; here it is always there (empty otherwise). Swagger describes it as an object keyed by
  // provider; the code returns a list (bug B18). Today: WithdrawalAPI.cpp:2775-2777.
  return boxpp::ServiceResult<WithdrawalHints>::of(expectValid(WithdrawalHintsValidator::create({
                                                                 .mandatory_withdrawal_methods   = offered,
                                                                 .allowed_withdrawal_amount      = allowance.allowed(),
                                                                 .inadmissible_mandatory_methods = inadmissibleMandatory,
                                                                 .inadmissible_optional_methods  = inadmissibleOptional,
                                                                 .limit_name                     = allowance.window(),
                                                                 .cleared_withdrawal_methods     = cleared,
                                                               }),
                                                               "WithdrawalHints"));
}

} // namespace

boxpp::ServiceResult<WithdrawalHints>
withdrawalHints(const BillingService& billing, const billing_api::PlayerId& player, const WithdrawalHintsRequest& request) noexcept
{
  // TODO(billing): review — changed from today: the player comes from the path (today the JWT).
  const MoneyConfig moneyConfig                            = expectValid(MoneyConfigValidator::create({
                                                                           .money_type_id = request.money_type_id(),
                                                                           .currency_id   = request.currency_id(),
                                              }),
                                              "MoneyConfig");
  const boxpp::ServiceResult<billing_api::Cents> available = billing.ledger().availableBalance(player, moneyConfig);
  if (!available.ok())
  {
    return boxpp::ServiceResult<WithdrawalHints>::ofError(*available.error);
  }

  const boxpp::ServiceResult<BillingPlayerProfile> profile = billing.players().profile(player);
  if (!profile.ok())
  {
    return boxpp::ServiceResult<WithdrawalHints>::ofError(*profile.error);
  }

  const std::int64_t availableCents = available.value->value();
  const std::int64_t amount         = request.amount().value();
  return billing.storage().read<WithdrawalHints>(
    [&billing, &profile, availableCents, &moneyConfig, amount](BillingTx& tx)
    {
      return hintsOf(billing, tx, *profile.value, availableCents, moneyConfig, amount);
    });
}

} // namespace billing::withdrawals
