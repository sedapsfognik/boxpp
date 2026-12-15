#include "billing/storage/BillingStorage.hpp"

#include <utility>

namespace billing
{

BillingStorage::BillingStorage(Lender lender) noexcept : lender_(std::move(lender))
{
}

std::optional<BillingFailure> BillingStorage::writeStatus(const std::function<std::optional<BillingFailure>(BillingTx&)>& work) const noexcept
{
  const Outcome<bool> outcome = write<bool>(
    [&work](BillingTx& tx) -> Outcome<bool>
    {
      if (const std::optional<BillingFailure> failed = work(tx))
      {
        return Outcome<bool>::fail(*failed);
      }
      return Outcome<bool>::of(true);
    });
  return outcome.failure;
}

Outcome<std::optional<PaymentTransactionData>> BillingStorage::latestRow(const boxpp::Uuid& uuid) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&uuid](BillingTx& tx)
    {
      return tx.latestRow(uuid);
    });
}

Outcome<std::optional<PaymentTransactionData>> BillingStorage::latestRowByPspTxId(const billing_api::PspTxId& pspTxId) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&pspTxId](BillingTx& tx)
    {
      return tx.latestRowByPspTxId(pspTxId);
    });
}

Outcome<std::vector<PaymentTransactionData>> BillingStorage::history(const boxpp::Uuid& uuid) const noexcept
{
  return read<std::vector<PaymentTransactionData>>(
    [&uuid](BillingTx& tx)
    {
      return tx.history(uuid);
    });
}

Outcome<std::optional<PaymentTransactionData>> BillingStorage::rowById(const billing_api::PaymentTransactionRowId& id) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&id](BillingTx& tx)
    {
      return tx.rowById(id);
    });
}

Outcome<std::optional<PaymentTransactionData>> BillingStorage::firstRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&uuid, type](BillingTx& tx)
    {
      return tx.firstRowOfType(uuid, type);
    });
}

Outcome<std::optional<PaymentTransactionData>> BillingStorage::latestRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) const noexcept
{
  return read<std::optional<PaymentTransactionData>>(
    [&uuid, type](BillingTx& tx)
    {
      return tx.latestRowOfType(uuid, type);
    });
}

Outcome<std::vector<PaymentTransactionData>> BillingStorage::playerRows(const billing_api::PlayerId& player,
                                                                        const std::vector<billing_api::TransactionType>& types,
                                                                        std::optional<std::chrono::system_clock::time_point> since) const noexcept
{
  return read<std::vector<PaymentTransactionData>>(
    [&player, &types, &since](BillingTx& tx)
    {
      return tx.playerRows(player, types, since);
    });
}

Outcome<std::vector<PaymentTransactionData>> BillingStorage::allPlayerRows(const billing_api::PlayerId& player) const noexcept
{
  return read<std::vector<PaymentTransactionData>>(
    [&player](BillingTx& tx)
    {
      return tx.allPlayerRows(player);
    });
}

Outcome<std::vector<PaymentTransactionData>> BillingStorage::latestRowsWithTypes(const std::vector<billing_api::TransactionType>& types) const noexcept
{
  return read<std::vector<PaymentTransactionData>>(
    [&types](BillingTx& tx)
    {
      return tx.latestRowsWithTypes(types);
    });
}

Outcome<std::vector<billing_api::OutboxRowId>> BillingStorage::pendingLedgerPostingIds(const boxpp::Uuid& transactionUuid) const noexcept
{
  return read<std::vector<billing_api::OutboxRowId>>(
    [&transactionUuid](BillingTx& tx)
    {
      return tx.pendingLedgerPostingIds(transactionUuid);
    });
}

Outcome<std::optional<PspData>> BillingStorage::psp(billing_api::PspId id) const noexcept
{
  return read<std::optional<PspData>>(
    [id](BillingTx& tx)
    {
      return tx.psp(id);
    });
}

Outcome<std::vector<PspData>> BillingStorage::psps() const noexcept
{
  return read<std::vector<PspData>>(
    [](BillingTx& tx)
    {
      return tx.psps();
    });
}

Outcome<std::optional<PspHintsData>> BillingStorage::hints(billing_api::PspId id, billing_api::Currency currency) const noexcept
{
  return read<std::optional<PspHintsData>>(
    [id, currency](BillingTx& tx)
    {
      return tx.hints(id, currency);
    });
}

Outcome<std::vector<PspHintsData>> BillingStorage::hintsOf(billing_api::PspId id) const noexcept
{
  return read<std::vector<PspHintsData>>(
    [id](BillingTx& tx)
    {
      return tx.hintsOf(id);
    });
}

Outcome<std::vector<PspHintsData>> BillingStorage::visibleHints(const billing_api::CountryId& country, const billing_api::PlayerId& player) const noexcept
{
  return read<std::vector<PspHintsData>>(
    [&country, &player](BillingTx& tx)
    {
      return tx.visibleHints(country, player);
    });
}

Outcome<std::vector<CountryTaxData>> BillingStorage::countryTaxes(billing_api::PspId id, const billing_api::CountryId& country) const noexcept
{
  return read<std::vector<CountryTaxData>>(
    [id, &country](BillingTx& tx)
    {
      return tx.countryTaxes(id, country);
    });
}

Outcome<std::optional<PlayerPaymentMethodData>> BillingStorage::paymentMethod(const billing_api::PlayerPaymentMethodId& id) const noexcept
{
  return read<std::optional<PlayerPaymentMethodData>>(
    [&id](BillingTx& tx)
    {
      return tx.paymentMethod(id);
    });
}

Outcome<std::vector<PlayerPaymentMethodData>> BillingStorage::paymentMethods(const billing_api::PlayerId& player) const noexcept
{
  return read<std::vector<PlayerPaymentMethodData>>(
    [&player](BillingTx& tx)
    {
      return tx.paymentMethods(player);
    });
}

Outcome<std::vector<KycCardData>> BillingStorage::kycCards(const billing_api::PlayerId& player) const noexcept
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
