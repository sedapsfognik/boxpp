#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/storage/CountryTaxData.hpp"
#include "generated/cpp/models/storage/KycCardData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodData.hpp"
#include "generated/cpp/models/storage/PspData.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"
#include "generated/cpp/types/CountryId.hpp"
#include "generated/cpp/types/OutboxRowId.hpp"
#include "generated/cpp/types/PaymentTransactionRowId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PlayerPaymentMethodId.hpp"
#include "generated/cpp/types/PspTxId.hpp"

#include <chrono>
#include <functional>
#include <optional>
#include <vector>

#include <boxpp/service/databases/PostgresConnectionGuard.hpp>
#include <boxpp/types/Uuid.hpp>

namespace billing
{

/// The `billing` database: the only door to billing's data. Every unit of work borrows one pooled
/// connection (billing's `billingPostgres()`), runs on it and gives it back. Its reads each run one
/// query on a connection of their own; write() runs work in one transaction (BillingTx), committed only
/// when it succeeds, and read() runs several reads on one connection. Everything that goes in or comes
/// out is a generated model of the spec (`…Data`, the requests), a strong type or an enum: no SQL, row
/// or sqlpp11 type leaves the storage (storage/BillingTx.cpp holds every query). The storage is written
/// by AI and performance-tested (boxpp's rule: no storage spec or generator), so it grows as the data
/// needs.
class BillingStorage
{
public:
  /// Lends a connection from the pool: empty when the pool isn't connected.
  using Lender = std::function<std::optional<boxpp::PostgresConnectionGuard>()>;

  explicit BillingStorage(Lender lender) noexcept;

  /// `work` in one transaction: committed when it returns a value, rolled back when it fails. Every
  /// statement waits at most 2 s for a lock (today's code waits forever; a request that can't get its
  /// row answers Unavailable instead).
  template<class T>
  Outcome<T> write(const std::function<Outcome<T>(BillingTx&)>& work) const noexcept;

  /// `work` on a connection, outside a transaction: several reads on one connection.
  template<class T>
  Outcome<T> read(const std::function<Outcome<T>(BillingTx&)>& work) const noexcept;

  /// The same as write(), for work with no value.
  std::optional<BillingFailure> writeStatus(const std::function<std::optional<BillingFailure>(BillingTx&)>& work) const noexcept;

  // Reads of committed data, one query each on a borrowed connection (BillingTx's of the same name
  // says what each returns).

  /// The uuid's latest row, std::nullopt when it has none.
  Outcome<std::optional<PaymentTransactionData>> latestRow(const boxpp::Uuid& uuid) const noexcept;

  /// The latest row carrying the provider's own id (any provider): how a webhook that names only the
  /// provider's id finds its payment.
  Outcome<std::optional<PaymentTransactionData>> latestRowByPspTxId(const billing_api::PspTxId& pspTxId) const noexcept;

  /// Every row of the uuid, oldest first.
  Outcome<std::vector<PaymentTransactionData>> history(const boxpp::Uuid& uuid) const noexcept;

  /// One row by its id.
  Outcome<std::optional<PaymentTransactionData>> rowById(const billing_api::PaymentTransactionRowId& id) const noexcept;

  /// The uuid's first row of `type` (the original request), std::nullopt when it has none.
  Outcome<std::optional<PaymentTransactionData>> firstRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) const noexcept;

  /// The uuid's latest row of `type`.
  Outcome<std::optional<PaymentTransactionData>> latestRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) const noexcept;

  /// Every row of a player with one of `types`, created at or after `since` (all when empty), newest first.
  Outcome<std::vector<PaymentTransactionData>> playerRows(const billing_api::PlayerId& player,
                                                          const std::vector<billing_api::TransactionType>& types,
                                                          std::optional<std::chrono::system_clock::time_point> since) const noexcept;

  /// Every player row (all their payments), oldest first.
  Outcome<std::vector<PaymentTransactionData>> allPlayerRows(const billing_api::PlayerId& player) const noexcept;

  /// The latest rows, one per uuid, of every payment whose latest row has one of `types`.
  Outcome<std::vector<PaymentTransactionData>> latestRowsWithTypes(const std::vector<billing_api::TransactionType>& types) const noexcept;

  /// The ids of the pending ledger postings of one payment transaction, oldest first.
  Outcome<std::vector<billing_api::OutboxRowId>> pendingLedgerPostingIds(const boxpp::Uuid& transactionUuid) const noexcept;

  /// One provider, std::nullopt when it has no row.
  Outcome<std::optional<PspData>> psp(billing_api::PspId id) const noexcept;

  /// Every provider, archived ones too.
  Outcome<std::vector<PspData>> psps() const noexcept;

  /// The provider's hints row for a player currency, std::nullopt when it has none.
  Outcome<std::optional<PspHintsData>> hints(billing_api::PspId id, billing_api::Currency currency) const noexcept;

  /// Every hints row of a provider (its player currencies).
  Outcome<std::vector<PspHintsData>> hintsOf(billing_api::PspId id) const noexcept;

  /// The cashier's hints rows for a player (BillingTx::visibleHints).
  Outcome<std::vector<PspHintsData>> visibleHints(const billing_api::CountryId& country, const billing_api::PlayerId& player) const noexcept;

  /// The provider's withholding taxes for a country.
  Outcome<std::vector<CountryTaxData>> countryTaxes(billing_api::PspId id, const billing_api::CountryId& country) const noexcept;

  /// One payment method, std::nullopt when there is none.
  Outcome<std::optional<PlayerPaymentMethodData>> paymentMethod(const billing_api::PlayerPaymentMethodId& id) const noexcept;

  /// A player's methods, oldest first.
  Outcome<std::vector<PlayerPaymentMethodData>> paymentMethods(const billing_api::PlayerId& player) const noexcept;

  /// The player's verified cards and IBANs, oldest first.
  Outcome<std::vector<KycCardData>> kycCards(const billing_api::PlayerId& player) const noexcept;

private:
  std::optional<boxpp::PostgresConnectionGuard> lend() const noexcept;

  Lender lender_;
};

} // namespace billing

#include "billing/storage/BillingStorage.tpp"
