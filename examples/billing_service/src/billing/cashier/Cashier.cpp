#include "billing/cashier/Cashier.hpp"

#include "billing/app/Billing.hpp"
#include "billing/cashier/CashierHints.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/storage/ProviderCatalog.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/CashierProvidersValidator.hpp"
#include "generated/cpp/models/FundsOrZeroValidator.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace billing::cashier
{

namespace
{

// The provider's fixed deposit fee as the cashier shows it: in the provider's currency, converted to the base
// currency when the entry's currency is the base one, unconverted when the conversion fails (GE:242-245).
FundsOrZero depositFeeOf(Billing& billing, const PaymentProviderData& provider, billing_api::Currency entryCurrency) noexcept
{
  const std::int64_t cents              = provider.deposit_fee_cents().value();
  const billing_api::Currency base      = billing.exchange().baseCurrency();
  const Outcome<std::int64_t> converted = entryCurrency == base ? billing.exchange().toBase(cents, provider.currency_id()) : Outcome<std::int64_t>::of(cents);
  const bool inBase                     = entryCurrency == base && converted.ok();
  return expectValid(FundsOrZeroValidator::create(FundsOrZero::Fields{
                       .money_type_id = billing_api::MoneyType::RealMoney,
                       .currency_id   = inBase ? base : provider.currency_id(),
                       .amount        = deposits::nonNegativeCents(inBase ? *converted.value : cents),
                     }),
                     "FundsOrZero");
}

// How many withdrawals the player finished, per real-money currency (PD:1175-1193 counts the
// WithdrawalWebhookApprovedByPaymentProvider rows of the money config).
std::map<billing_api::Currency, std::uint64_t> finishedWithdrawalsByCurrency(const std::vector<PaymentTransactionData>& rows) noexcept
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

} // namespace

Outcome<CashierProviders> cashierProviders(Billing& billing, const billing_api::PlayerId& player) noexcept
{
  const Outcome<BillingPlayerProfile> profile = billing.players().profile(player);
  if (!profile.ok())
  {
    return Outcome<CashierProviders>::fail(*profile.failure);
  }
  // TODO(account_service): today the player's main balance must exist and be real money, else 500
  // MainPlayerBalanceNotFound (GE:164-169); the profile doesn't say, so it isn't checked.
  if (!profile.value->traffic_country_id())
  {
    return Outcome<CashierProviders>::fail(internal("No traffic country id found for player " + std::to_string(player.value())));
  }
  const billing_api::CountryId country                  = *profile.value->traffic_country_id();
  const Outcome<std::vector<ProviderHintsData>> visible = billing.storage().read<std::vector<ProviderHintsData>>(
    [&country, &player](BillingTx& tx)
    {
      return storage::visibleHints(tx, country, player);
    });
  if (!visible.ok())
  {
    return Outcome<CashierProviders>::fail(*visible.failure);
  }
  const Outcome<std::vector<PaymentProviderData>> catalog = billing.storage().read<std::vector<PaymentProviderData>>(
    [](BillingTx& tx)
    {
      return storage::providers(tx);
    });
  if (!catalog.ok())
  {
    return Outcome<CashierProviders>::fail(*catalog.failure);
  }
  const Outcome<std::vector<PaymentTransactionData>> withdrawals = billing.storage().read<std::vector<PaymentTransactionData>>(
    [&player](BillingTx& tx)
    {
      return storage::playerRows(tx, player, {billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider}, std::nullopt);
    });
  if (!withdrawals.ok())
  {
    return Outcome<CashierProviders>::fail(*withdrawals.failure);
  }
  std::map<billing_api::PspId, const PaymentProviderData*> byId;
  for (const PaymentProviderData& provider : *catalog.value)
  {
    byId.insert_or_assign(provider.id(), &provider);
  }
  const std::map<billing_api::Currency, std::uint64_t> finished = finishedWithdrawalsByCurrency(*withdrawals.value);
  std::vector<CashierProvider> entries;
  for (const ProviderHintsData& hints : *visible.value)
  {
    // TODO(billing): a player without a Deposit limit row sees no provider at all, and the remainder ignores the
    // currency and expired periods (bug B23, GE:204-207, PLS:260-280); kept, as account_service reports it.
    if (!profile.value->has_deposit_limit() || !profile.value->deposit_limit_remaining())
    {
      continue;
    }
    const PaymentProviderData* const* const provider = boxpp::valueAt(byId, hints.psp_id());
    if (!provider)
    {
      return Outcome<CashierProviders>::fail(internal("hints row of an unknown provider " + billing_api::toStringStd(hints.psp_id())));
    }
    const std::uint64_t* const done = boxpp::valueAt(finished, hints.currency_id());
    entries.push_back(cashierProvider(**provider,
                                      hints,
                                      profile.value->min_deposit(),
                                      profile.value->deposit_limit_remaining()->value(),
                                      done ? *done : 0,
                                      depositFeeOf(billing, **provider, hints.currency_id()),
                                      billing.settings().max_deposit_hints()));
  }
  return Outcome<CashierProviders>::of(expectValid(CashierProvidersValidator::create(CashierProviders::Fields{.providers = entries}), "CashierProviders"));
}

} // namespace billing::cashier
