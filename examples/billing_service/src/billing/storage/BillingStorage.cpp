#include "billing/storage/BillingStorage.hpp"

#include <utility>

namespace billing
{

BillingStorage::BillingStorage(Lender lender,
                               const boxpp::Outbox& outbox,
                               const billing_api::LedgerServiceAdminClient& ledgerAdmin,
                               EventsConnection events) noexcept
  : lender_(std::move(lender))
  , outbox_(outbox)
  , ledgerAdmin_(ledgerAdmin)
  , events_(std::move(events))
{
}

BillingTx BillingStorage::inside(boxpp::SqlTransaction& sql) const noexcept
{
  return BillingTx(sql, ledgerAdmin_, events_);
}

std::optional<boxpp::Failure> BillingStorage::writeStatus(const std::function<std::optional<boxpp::Failure>(BillingTx&)>& work) const noexcept
{
  const boxpp::Outcome<bool> outcome = write<bool>(
    [&work](BillingTx& tx) -> boxpp::Outcome<bool>
    {
      if (const std::optional<boxpp::Failure> failed = work(tx))
      {
        return boxpp::Outcome<bool>::fail(*failed);
      }

      return boxpp::Outcome<bool>::of(true);
    });
  return outcome.failure;
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingStorage::latestRow(const boxpp::Uuid& uuid) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&uuid](BillingTx& tx)
    {
      return tx.latestRow(uuid);
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingStorage::latestRowByPspTxId(const billing_api::PspTxId& pspTxId) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&pspTxId](BillingTx& tx)
    {
      return tx.latestRowByPspTxId(pspTxId);
    });
}

boxpp::Outcome<std::vector<PaymentTransactionData>> BillingStorage::history(const boxpp::Uuid& uuid) const noexcept
{
  return read<std::vector<PaymentTransactionData>>(
    [&uuid](BillingTx& tx)
    {
      return tx.history(uuid);
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingStorage::rowById(const billing_api::PaymentTransactionRowId& id) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&id](BillingTx& tx)
    {
      return tx.rowById(id);
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingStorage::firstRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&uuid, type](BillingTx& tx)
    {
      return tx.firstRowOfType(uuid, type);
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingStorage::latestRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&uuid, type](BillingTx& tx)
    {
      return tx.latestRowOfType(uuid, type);
    });
}

boxpp::Outcome<std::vector<PaymentTransactionData>> BillingStorage::playerRows(const billing_api::PlayerId& player,
                                                                               const std::vector<billing_api::TransactionType>& types,
                                                                               std::optional<std::chrono::system_clock::time_point> since) const noexcept
{
  return read<std::vector<PaymentTransactionData>>(
    [&player, &types, &since](BillingTx& tx)
    {
      return tx.playerRows(player, types, since);
    });
}

boxpp::Outcome<std::vector<PaymentTransactionData>> BillingStorage::allPlayerRows(const billing_api::PlayerId& player) const noexcept
{
  return read<std::vector<PaymentTransactionData>>(
    [&player](BillingTx& tx)
    {
      return tx.allPlayerRows(player);
    });
}

boxpp::Outcome<std::vector<PaymentTransactionData>> BillingStorage::latestRowsWithTypes(const std::vector<billing_api::TransactionType>& types) const noexcept
{
  return read<std::vector<PaymentTransactionData>>(
    [&types](BillingTx& tx)
    {
      return tx.latestRowsWithTypes(types);
    });
}

boxpp::Outcome<std::optional<PspData>> BillingStorage::psp(billing_api::PspId id) const noexcept
{
  return read<std::optional<PspData>>(
    [id](BillingTx& tx)
    {
      return tx.psp(id);
    });
}

boxpp::Outcome<std::vector<PspData>> BillingStorage::psps() const noexcept
{
  return read<std::vector<PspData>>(
    [](BillingTx& tx)
    {
      return tx.psps();
    });
}

boxpp::Outcome<std::optional<PspHintsData>> BillingStorage::hints(billing_api::PspId id, billing_api::Currency currency) const noexcept
{
  return read<std::optional<PspHintsData>>(
    [id, currency](BillingTx& tx)
    {
      return tx.hints(id, currency);
    });
}

boxpp::Outcome<std::vector<PspHintsData>> BillingStorage::hintsOf(billing_api::PspId id) const noexcept
{
  return read<std::vector<PspHintsData>>(
    [id](BillingTx& tx)
    {
      return tx.hintsOf(id);
    });
}

boxpp::Outcome<std::vector<PspHintsData>> BillingStorage::visibleHints(const billing_api::CountryId& country,
                                                                       const billing_api::PlayerId& player) const noexcept
{
  return read<std::vector<PspHintsData>>(
    [&country, &player](BillingTx& tx)
    {
      return tx.visibleHints(country, player);
    });
}

boxpp::Outcome<std::vector<CountryTaxData>> BillingStorage::countryTaxes(billing_api::PspId id, const billing_api::CountryId& country) const noexcept
{
  return read<std::vector<CountryTaxData>>(
    [id, &country](BillingTx& tx)
    {
      return tx.countryTaxes(id, country);
    });
}

boxpp::Outcome<std::optional<PlayerPaymentMethodData>> BillingStorage::paymentMethod(const billing_api::PlayerPaymentMethodId& id) const noexcept
{
  return read<std::optional<PlayerPaymentMethodData>>(
    [&id](BillingTx& tx)
    {
      return tx.paymentMethod(id);
    });
}

boxpp::Outcome<std::vector<PlayerPaymentMethodData>> BillingStorage::paymentMethods(const billing_api::PlayerId& player) const noexcept
{
  return read<std::vector<PlayerPaymentMethodData>>(
    [&player](BillingTx& tx)
    {
      return tx.paymentMethods(player);
    });
}

boxpp::Outcome<std::vector<KycCardData>> BillingStorage::kycCards(const billing_api::PlayerId& player) const noexcept
{
  return read<std::vector<KycCardData>>(
    [&player](BillingTx& tx)
    {
      return tx.kycCards(player);
    });
}

std::optional<boxpp::PostgresConnectionGuard> BillingStorage::lend() const noexcept
{
  if (!lender_)
  {
    return std::nullopt;
  }

  return lender_();
}

} // namespace billing
