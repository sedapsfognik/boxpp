#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/CashierPspsValidator.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "logic/cashier/CashierHints.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/deposits/CentsValues.hpp"
#include "service/BillingService.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

// The cashier: the providers the player may deposit with, and each one's amounts (today's GET
// /public/players/{id}/psps, GE:150-262). Every failure answers 503.

boxpp::ServiceResult<CashierPsps> BillingService::getCashierPsps(const billing_api::PlayerId& player) noexcept
{
  const boxpp::ServiceResult<BillingPlayerProfile> profile = getPlayers().getProfile(player);
  if (!profile.ok())
  {
    return boxpp::ServiceResult<CashierPsps>::ofError(as503(*profile.error));
  }

  // TODO(account_service): today the player's main balance must exist and be real money, else 500
  // MainPlayerBalanceNotFound (GE:164-169); the profile doesn't say, so it isn't checked.
  if (!profile.value->traffic_country_id())
  {
    return boxpp::ServiceResult<CashierPsps>::ofError(as503(billing::internal("No traffic country id found for player " + std::to_string(player.value()))));
  }

  const boxpp::StorageResult<std::vector<PspHintsData>> visibleHints = getStorage().getVisibleHints(*profile.value->traffic_country_id(), player);
  if (!visibleHints.ok())
  {
    return boxpp::ServiceResult<CashierPsps>::ofError(as503(boxpp::asServiceError(boxpp::errorOf(visibleHints))));
  }

  const boxpp::StorageResult<std::vector<PspData>> catalog = getStorage().getPsps();
  if (!catalog.ok())
  {
    return boxpp::ServiceResult<CashierPsps>::ofError(as503(boxpp::asServiceError(boxpp::errorOf(catalog))));
  }

  const boxpp::StorageResult<std::vector<PaymentTransactionData>> withdrawals =
    getStorage().getPlayerRows(player, {billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider}, std::nullopt);

  if (!withdrawals.ok())
  {
    return boxpp::ServiceResult<CashierPsps>::ofError(as503(boxpp::asServiceError(boxpp::errorOf(withdrawals))));
  }

  // A fee is shown in the base currency when the entry's currency is the base one: the conversions the
  // decision needs, one per provider (none for a player who sees no provider). One that fails leaves the fee
  // unconverted (GE:242-245).
  const billing_api::Currency baseCurrency = getExchange().getBaseCurrency();
  const bool seesPsps                      = profile.value->has_deposit_limit() && profile.value->deposit_limit_remaining();
  std::map<billing_api::PspId, std::int64_t> feesInBase;
  for (const PspHintsData& hints : seesPsps ? *visibleHints.value : std::vector<PspHintsData>{})
  {
    for (const PspData& psp : *catalog.value)
    {
      if (psp.id() == hints.psp_id() && hints.currency_id() == baseCurrency && !boxpp::valueAt(feesInBase, psp.id()))
      {
        const boxpp::ServiceResult<std::int64_t> converted = getExchange().toBase(psp.deposit_fee_cents().value(), psp.currency_id());
        if (converted.ok())
        {
          feesInBase.insert_or_assign(psp.id(), *converted.value);
        }
      }
    }
  }

  const boxpp::ServiceResult<CashierPsps> entries =
    getCashierEntries(*profile.value, *visibleHints.value, *catalog.value, *withdrawals.value, baseCurrency, feesInBase, getSettings().max_deposit_hints());

  return entries.ok() ? entries : boxpp::ServiceResult<CashierPsps>::ofError(as503(*entries.error));
}

boxpp::ServiceResult<CashierPsps> BillingService::getCashierEntries(const BillingPlayerProfile& profile,
                                                                    const std::vector<PspHintsData>& visible,
                                                                    const std::vector<PspData>& catalog,
                                                                    const std::vector<PaymentTransactionData>& finishedWithdrawals,
                                                                    const billing_api::Currency base,
                                                                    const std::map<billing_api::PspId, std::int64_t>& feesInBase,
                                                                    const std::uint32_t maxDepositHints) noexcept
{
  std::map<billing_api::PspId, const PspData*> byId;
  for (const PspData& psp : catalog)
  {
    byId.insert_or_assign(psp.id(), &psp);
  }

  const std::map<billing_api::Currency, std::uint64_t> finishedWithdrawalsByCurrency = getFinishedWithdrawalsByCurrency(finishedWithdrawals);
  std::vector<CashierPsp> entries;
  for (const PspHintsData& hints : visible)
  {
    // TODO(billing): a player without a Deposit limit row sees no provider at all, and the remainder ignores the
    // currency and expired periods (bug B23, GE:204-207, PLS:260-280); kept, as account_service reports it.
    if (!profile.has_deposit_limit() || !profile.deposit_limit_remaining())
    {
      continue;
    }

    const PspData* const* const psp = boxpp::valueAt(byId, hints.psp_id());
    if (!psp)
    {
      return boxpp::ServiceResult<CashierPsps>::ofError(billing::internal("hints row of an unknown provider " + billing_api::toStringStd(hints.psp_id())));
    }

    const std::uint64_t* const done   = boxpp::valueAt(finishedWithdrawalsByCurrency, hints.currency_id());
    const std::int64_t* const feeBase = boxpp::valueAt(feesInBase, hints.psp_id());
    entries.push_back(
      billing::cashier::getCashierPsp(**psp,
                                      hints,
                                      profile.min_deposit(),
                                      profile.deposit_limit_remaining()->value(),
                                      done ? *done : 0,
                                      getDepositFeeOf(**psp, hints.currency_id(), base, feeBase ? std::optional<std::int64_t>(*feeBase) : std::nullopt),
                                      maxDepositHints));
  }

  return boxpp::ServiceResult<CashierPsps>::of(billing::expectValid(CashierPspsValidator::create({.psps = entries}), "CashierPsps"));
}

FundsOrZero BillingService::getDepositFeeOf(const PspData& psp,
                                            const billing_api::Currency entryCurrency,
                                            const billing_api::Currency base,
                                            const std::optional<std::int64_t>& feeInBase) noexcept
{
  const bool inBase = entryCurrency == base && feeInBase.has_value();
  return billing::expectValid(FundsOrZeroValidator::create({
                                .money_type_id = billing_api::MoneyType::RealMoney,
                                .currency_id   = inBase ? base : psp.currency_id(),
                                .amount        = billing::deposits::getNonNegativeCents(inBase ? *feeInBase : psp.deposit_fee_cents().value()),
                              }),
                              "FundsOrZero");
}

std::map<billing_api::Currency, std::uint64_t> BillingService::getFinishedWithdrawalsByCurrency(const std::vector<PaymentTransactionData>& rows) noexcept
{
  std::map<billing_api::Currency, std::uint64_t> counts;
  for (const PaymentTransactionData& row : rows)
  {
    if (row.money_type_id() != billing_api::MoneyType::RealMoney)
    {
      continue;
    }

    const std::uint64_t* const counted = boxpp::valueAt(counts, row.currency_id());
    counts.insert_or_assign(row.currency_id(), counted ? *counted + 1 : 1);
  }

  return counts;
}
