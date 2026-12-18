#include "billing/players/PlayerDirectory.hpp"
#include "generated/cpp/models/ClearedMethodValidator.hpp"
#include "generated/cpp/models/InadmissibleMethodValidator.hpp"
#include "generated/cpp/models/MoneyConfigValidator.hpp"
#include "generated/cpp/models/WithdrawalHintsValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/LimitRules.hpp"
#include "logic/withdrawals/MandatoryMethods.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingStorage.hpp"
#include "storage/BillingTx.hpp"

#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceErrors.hpp>

// Today's POST /public/withdrawal/hints (WithdrawalAPI.cpp:2640-2780): the methods a withdrawal of the amount would
// go to (the mandatory ones, then the deposits' providers for the rest), those the limits refuse, and the most the
// global limits allow. A refusal answers 400, a database or a service that failed 503.

boxpp::ServiceResult<WithdrawalHints> BillingService::getWithdrawalHints(const billing_api::PlayerId& player, const WithdrawalHintsRequest& request) noexcept
{
  // TODO(billing): review — changed from today: the player comes from the path (today the JWT).
  const MoneyConfig moneyConfig = billing::expectValid(MoneyConfigValidator::create({
                                                         .moneyTypeId = request.moneyTypeId(),
                                                         .currencyId  = request.currencyId(),
                                                       }),
                                                       "MoneyConfig");

  const boxpp::ServiceResult<billing_api::Cents> availableBalance = getLedger().getAvailableBalance(player, moneyConfig);
  if (!availableBalance.ok())
  {
    return boxpp::ServiceResult<WithdrawalHints>::ofError(as400Or503(*availableBalance.error));
  }

  const boxpp::ServiceResult<BillingPlayerProfile> profile = getPlayers().getProfile(player);
  if (!profile.ok())
  {
    return boxpp::ServiceResult<WithdrawalHints>::ofError(as400Or503(*profile.error));
  }

  const std::int64_t availableCents = availableBalance.value->value();
  const std::int64_t amount         = request.amount().value();
  return answered(getStorage().read<WithdrawalHints>(
                    [this, &profile, availableCents, &moneyConfig, amount](billing::BillingTx& tx)
                    {
                      return getWithdrawalHintsIn(getPlayers(), getSettings(), tx, *profile.value, availableCents, moneyConfig, amount);
                    }),
                  as400Or503);
}

InadmissibleMethod BillingService::getInadmissibleMethod(const WithdrawalMethod& method, const WithdrawalLimitVerdict& verdict) noexcept
{
  return billing::expectValid(InadmissibleMethodValidator::create({
                                .id      = method.playerPaymentMethodId(),
                                .account = method.account(),
                                .limit   = verdict.crossedLimit(),
                                .pspId   = method.pspId(),
                              }),
                              "InadmissibleMethod");
}

boxpp::ServiceResult<std::vector<WithdrawalMethod>> BillingService::getAdmissibleMethods(const billing::PlayerDirectory& players,
                                                                                         const BillingSettings& settings,
                                                                                         billing::BillingTx& tx,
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
    if (kept && *kept == method.playerPaymentMethodId())
    {
      allowed.push_back(method);
      continue;
    }

    const std::int64_t amount = method.funds().amount().value();

    const auto verdict = TRY(checkWithdrawalLimits(players, settings, tx, profile, available, moneyConfig, amount, method.pspId(), std::string()));

    if (verdict.corrected().value() < amount)
    {
      inadmissible.push_back(getInadmissibleMethod(method, verdict));
      continue;
    }

    allowed.push_back(method);
  }

  return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::of(std::move(allowed));
}

boxpp::ServiceResult<WithdrawalHints> BillingService::getWithdrawalHintsIn(const billing::PlayerDirectory& players,
                                                                           const BillingSettings& settings,
                                                                           billing::BillingTx& tx,
                                                                           const BillingPlayerProfile& profile,
                                                                           std::int64_t available,
                                                                           const MoneyConfig& moneyConfig,
                                                                           std::int64_t amount) noexcept
{
  const billing_api::PlayerId& playerId = profile.playerId();
  const auto globalWithdrawalUsage      = TRY(getGlobalWithdrawalUsage(settings, tx, playerId, moneyConfig));

  const GlobalAllowance allowance = billing::withdrawals::getAllowedByGlobalLimits(globalWithdrawalUsage);
  if (amount > allowance.allowed().value())
  {
    return boxpp::ServiceResult<WithdrawalHints>::ofError(
      billing::badRequest(billing_api::WithdrawalErrorCode::GlobalWithdrawalLimitError, "failed due to global withdrawal limit exceeded"));
  }

  const auto mandatoryMethods = TRY(getMandatoryMethods(tx, playerId, moneyConfig));

  const auto mandatory = TRY(billing::withdrawals::withParsedAccounts(mandatoryMethods));

  std::vector<InadmissibleMethod> inadmissibleMandatory;
  std::vector<InadmissibleMethod> inadmissibleOptional;
  std::vector<ClearedMethod> cleared;
  std::vector<WithdrawalMethod> offered = mandatory;
  const std::int64_t remaining          = billing::withdrawals::getRemainingAmount(mandatory, amount);
  const WithdrawalMethod* lastMandatory = boxpp::lastOf(mandatory);
  if (lastMandatory && remaining > 0)
  {
    // The rest may go to any method the player deposited with; the last mandatory one always takes it.
    const auto depositMethods = TRY(getDepositMethods(tx, playerId, moneyConfig, remaining));

    const auto optional = TRY(billing::withdrawals::withParsedAccounts(depositMethods));

    const auto admissibleMethods =
      TRY(getAdmissibleMethods(players, settings, tx, profile, available, moneyConfig, optional, lastMandatory->playerPaymentMethodId(), inadmissibleOptional));

    for (const WithdrawalMethod& method : admissibleMethods)
    {
      cleared.push_back(billing::expectValid(ClearedMethodValidator::create({
                                               .id      = method.playerPaymentMethodId(),
                                               .account = method.account(),
                                             }),
                                             "ClearedMethod"));
    }
  }
  else
  {
    // Amount 0 asks for the most the global limits allow.
    const std::int64_t wanted = amount == 0 ? allowance.allowed().value() : amount;

    const auto admissibleMethods = TRY(getAdmissibleMethods(
      players, settings, tx, profile, available, moneyConfig, billing::withdrawals::coverAmount(mandatory, wanted), std::nullopt, inadmissibleMandatory));

    offered = admissibleMethods;
  }

  // TODO(billing): today `cleared_withdrawal_methods` is in the answer only when optional methods were
  // looked for; here it is always there (empty otherwise). Swagger describes it as an object keyed by
  // provider; the code returns a list (bug B18). Today: WithdrawalAPI.cpp:2775-2777.
  return boxpp::ServiceResult<WithdrawalHints>::of(billing::expectValid(WithdrawalHintsValidator::create({
                                                                          .mandatoryWithdrawalMethods   = offered,
                                                                          .allowedWithdrawalAmount      = allowance.allowed(),
                                                                          .inadmissibleMandatoryMethods = inadmissibleMandatory,
                                                                          .inadmissibleOptionalMethods  = inadmissibleOptional,
                                                                          .limitName                    = allowance.window(),
                                                                          .clearedWithdrawalMethods     = cleared,
                                                                        }),
                                                                        "WithdrawalHints"));
}
