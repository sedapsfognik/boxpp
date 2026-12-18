#include "storage/BillingStorage.hpp"

#include <utility>

namespace billing
{

BillingStorage::BillingStorage(boxpp::PostgresConnectionGuard::Lender lender,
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

std::optional<boxpp::ServiceError> BillingStorage::writeStatus(const std::function<std::optional<boxpp::ServiceError>(BillingTx&)>& work) const noexcept
{
  const boxpp::ServiceResult<bool> outcome = write<bool>(
    [&work](BillingTx& tx) -> boxpp::ServiceResult<bool>
    {
      if (const std::optional<boxpp::ServiceError> failed = work(tx))
      {
        return boxpp::ServiceResult<bool>::ofError(*failed);
      }

      return boxpp::ServiceResult<bool>::of(true);
    });

  return outcome.error;
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingStorage::getLatestRow(const boxpp::Uuid& uuid) const noexcept
{
  return readStored<std::optional<PaymentTransactionData>>(
    [&uuid](BillingTx& tx)
    {
      return tx.getLatestRow(uuid);
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingStorage::getLatestRowByPspTxId(const billing_api::PspTxId& getPspTxId) const noexcept
{
  return readStored<std::optional<PaymentTransactionData>>(
    [&getPspTxId](BillingTx& tx)
    {
      return tx.getLatestRowByPspTxId(pspTxId);
    });
}

boxpp::StorageResult<std::vector<PaymentTransactionData>> BillingStorage::getHistory(const boxpp::Uuid& uuid) const noexcept
{
  return readStored<std::vector<PaymentTransactionData>>(
    [&uuid](BillingTx& tx)
    {
      return tx.getHistory(uuid);
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingStorage::getRowById(const billing_api::PaymentTransactionRowId& id) const noexcept
{
  return readStored<std::optional<PaymentTransactionData>>(
    [&id](BillingTx& tx)
    {
      return tx.getRowById(id);
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingStorage::getFirstRowOfType(const boxpp::Uuid& uuid,
                                                                                              billing_api::TransactionType type) const noexcept
{
  return readStored<std::optional<PaymentTransactionData>>(
    [&uuid, type](BillingTx& tx)
    {
      return tx.getFirstRowOfType(uuid, type);
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingStorage::getLatestRowOfType(const boxpp::Uuid& uuid,
                                                                                               billing_api::TransactionType type) const noexcept
{
  return readStored<std::optional<PaymentTransactionData>>(
    [&uuid, type](BillingTx& tx)
    {
      return tx.getLatestRowOfType(uuid, type);
    });
}

boxpp::StorageResult<std::vector<PaymentTransactionData>>
BillingStorage::getPlayerRows(const billing_api::PlayerId& player,
                              const std::vector<billing_api::TransactionType>& types,
                              std::optional<std::chrono::system_clock::time_point> since) const noexcept
{
  return readStored<std::vector<PaymentTransactionData>>(
    [&player, &types, &since](BillingTx& tx)
    {
      return tx.getPlayerRows(player, types, since);
    });
}

boxpp::StorageResult<std::vector<PaymentTransactionData>> BillingStorage::getAllPlayerRows(const billing_api::PlayerId& player) const noexcept
{
  return readStored<std::vector<PaymentTransactionData>>(
    [&player](BillingTx& tx)
    {
      return tx.getAllPlayerRows(player);
    });
}

boxpp::StorageResult<std::vector<PaymentTransactionData>>
BillingStorage::getLatestRowsWithTypes(const std::vector<billing_api::TransactionType>& types) const noexcept
{
  return readStored<std::vector<PaymentTransactionData>>(
    [&types](BillingTx& tx)
    {
      return tx.getLatestRowsWithTypes(types);
    });
}

boxpp::StorageResult<std::optional<PspData>> BillingStorage::getPsp(billing_api::PspId id) const noexcept
{
  return readStored<std::optional<PspData>>(
    [id](BillingTx& tx)
    {
      return tx.getPsp(id);
    });
}

boxpp::StorageResult<std::vector<PspData>> BillingStorage::getPsps() const noexcept
{
  return readStored<std::vector<PspData>>(
    [](BillingTx& tx)
    {
      return tx.getPsps();
    });
}

boxpp::StorageResult<std::optional<PspHintsData>> BillingStorage::getHints(billing_api::PspId id, billing_api::Currency currency) const noexcept
{
  return readStored<std::optional<PspHintsData>>(
    [id, currency](BillingTx& tx)
    {
      return tx.getHints(id, currency);
    });
}

boxpp::StorageResult<std::vector<PspHintsData>> BillingStorage::getHintsOf(billing_api::PspId id) const noexcept
{
  return readStored<std::vector<PspHintsData>>(
    [id](BillingTx& tx)
    {
      return tx.getHintsOf(id);
    });
}

boxpp::StorageResult<std::vector<PspHintsData>> BillingStorage::getVisibleHints(const billing_api::CountryId& country,
                                                                                const billing_api::PlayerId& player) const noexcept
{
  return readStored<std::vector<PspHintsData>>(
    [&country, &player](BillingTx& tx)
    {
      return tx.getVisibleHints(country, player);
    });
}

boxpp::StorageResult<std::vector<CountryTaxData>> BillingStorage::getCountryTaxes(billing_api::PspId id, const billing_api::CountryId& country) const noexcept
{
  return readStored<std::vector<CountryTaxData>>(
    [id, &country](BillingTx& tx)
    {
      return tx.getCountryTaxes(id, country);
    });
}

boxpp::StorageResult<std::optional<PlayerPaymentMethodData>> BillingStorage::getPaymentMethod(const billing_api::PlayerPaymentMethodId& id) const noexcept
{
  return readStored<std::optional<PlayerPaymentMethodData>>(
    [&id](BillingTx& tx)
    {
      return tx.getPaymentMethod(id);
    });
}

boxpp::StorageResult<std::vector<PlayerPaymentMethodData>> BillingStorage::getPaymentMethods(const billing_api::PlayerId& player) const noexcept
{
  return readStored<std::vector<PlayerPaymentMethodData>>(
    [&player](BillingTx& tx)
    {
      return tx.getPaymentMethods(player);
    });
}

boxpp::StorageResult<std::vector<KycCardData>> BillingStorage::getKycCards(const billing_api::PlayerId& player) const noexcept
{
  return readStored<std::vector<KycCardData>>(
    [&player](BillingTx& tx)
    {
      return tx.getKycCards(player);
    });
}

} // namespace billing
