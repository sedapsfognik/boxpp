#include "billing/storage/PaymentMethods.hpp"

// Generated at build time from db/billing/schema.sql: db::billing::PlayerPaymentMethod, db::billing::KycAmlCard
#include "billing/core/Failures.hpp"
#include "billing/storage/Columns.hpp"
#include "billing/storage/Run.hpp"
#include "db/billing.h"
#include "generated/cpp/enums/PaymentMethodStatusConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/storage/KycCardDataValidator.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodDataValidator.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

// `auto` in this file names only sqlpp11's types (a statement, a result, a row).

namespace billing::storage
{

namespace
{

template<typename Row>
Outcome<PlayerPaymentMethodData> methodOf(const Row& row)
{
  const std::optional<billing_api::PlayerPaymentMethodId> id = strongFromColumn<billing_api::PlayerPaymentMethodId>(static_cast<std::int64_t>(row.id.value()));
  const std::optional<billing_api::PlayerId> player =
    row.playerId.value() < 1 ? std::nullopt : strongFromColumn<billing_api::PlayerId>(static_cast<std::uint64_t>(row.playerId.value()));
  const std::optional<billing_api::PspId> provider       = enumFromColumn<billing_api::PspId>(row.pspId.value());
  const std::optional<billing_api::ProviderPayload> data = strongFromColumn<billing_api::ProviderPayload>(std::string(row.data.value()));
  const std::string accountText                          = std::string(row.paymentAccount.value());
  // Today's column is NOT NULL DEFAULT '': an empty account is no account.
  const std::optional<billing_api::PaymentAccount> account = accountText.empty() ? std::nullopt : strongFromColumn<billing_api::PaymentAccount>(accountText);
  const std::optional<billing_api::PaymentMethodStatus> status = enumFromColumn<billing_api::PaymentMethodStatus>(row.paymentMethodStatusId.value());
  if (!id || !player || !provider || !data || (!accountText.empty() && !account) || !status)
  {
    return Outcome<PlayerPaymentMethodData>::fail(internal("player_payment_method row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<PlayerPaymentMethodData> made = PlayerPaymentMethodDataValidator::create(PlayerPaymentMethodData::Fields{
    .id                       = *id,
    .player_id                = *player,
    .psp_id                   = *provider,
    .data                     = *data,
    .payment_account          = account,
    .payment_method_status_id = *status,
    .created_at               = row.createdAt.value(),
  });
  if (!made.model)
  {
    return Outcome<PlayerPaymentMethodData>::fail(internal("player_payment_method row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return Outcome<PlayerPaymentMethodData>::of(*made.model);
}

template<typename Row>
Outcome<KycCardData> cardOf(const Row& row)
{
  const std::string verification                     = std::string(row.verificationId.value());
  const std::optional<billing_api::ExternalRefId> id = strongFromColumn<billing_api::ExternalRefId>(verification);
  const std::optional<billing_api::PlayerId> player =
    row.playerId.value() < 1 ? std::nullopt : strongFromColumn<billing_api::PlayerId>(static_cast<std::uint64_t>(row.playerId.value()));
  const std::optional<billing_api::CardMask> cardMask =
    row.cardMask.is_null() ? std::nullopt : strongFromColumn<billing_api::CardMask>(std::string(row.cardMask.value()));
  const std::optional<billing_api::PaymentAccount> iban =
    row.ibanMask.is_null() ? std::nullopt : strongFromColumn<billing_api::PaymentAccount>(std::string(row.ibanMask.value()));
  if (!id || !player || (!row.cardMask.is_null() && !cardMask) || (!row.ibanMask.is_null() && !iban))
  {
    return Outcome<KycCardData>::fail(internal("kyc_aml_card row '" + verification + "' breaks its model"));
  }
  const boxpp::CreateResult<KycCardData> made = KycCardDataValidator::create(KycCardData::Fields{
    .verification_id = *id,
    .player_id       = *player,
    .card_mask       = cardMask,
    .iban_mask       = iban,
    .created_at      = row.createdAt.value(),
  });
  if (!made.model)
  {
    return Outcome<KycCardData>::fail(internal("kyc_aml_card row '" + verification + "': " + made.error.value_or("")));
  }
  return Outcome<KycCardData>::of(*made.model);
}

// Every row of a result through `read`, in its order; the first broken row fails them all.
template<typename Data, typename Result, typename Read>
Outcome<std::vector<Data>> allOf(Result& result, const Read& read)
{
  std::vector<Data> rows;
  for (const auto& row : result)
  {
    Outcome<Data> data = read(row);
    if (!data.ok())
    {
      return Outcome<std::vector<Data>>::fail(*data.failure);
    }
    rows.push_back(std::move(*data.value));
  }
  return Outcome<std::vector<Data>>::of(std::move(rows));
}

// The first row of a result through `read`, std::nullopt when there is none.
template<typename Data, typename Result, typename Read>
Outcome<std::optional<Data>> firstOf(Result& result, const Read& read)
{
  for (const auto& row : result)
  {
    Outcome<Data> data = read(row);
    if (!data.ok())
    {
      return Outcome<std::optional<Data>>::fail(*data.failure);
    }
    return Outcome<std::optional<Data>>::of(std::move(*data.value));
  }
  return Outcome<std::optional<Data>>::of(std::nullopt);
}

// The method a select found, else the one an insert of `method` makes (today's select-then-insert).
template<typename Found>
Outcome<PlayerPaymentMethodData> foundOrInserted(BillingTx& tx, Found& found, const NewPlayerPaymentMethodData& method)
{
  const Outcome<std::optional<PlayerPaymentMethodData>> existing = firstOf<PlayerPaymentMethodData>(found,
                                                                                                    [](const auto& row)
                                                                                                    {
                                                                                                      return methodOf(row);
                                                                                                    });
  if (!existing.ok())
  {
    return Outcome<PlayerPaymentMethodData>::fail(*existing.failure);
  }
  if (*existing.value)
  {
    return Outcome<PlayerPaymentMethodData>::of(**existing.value);
  }
  const db::billing::PlayerPaymentMethod table{};
  const std::string account                                    = method.payment_account() ? std::string(method.payment_account()->value()) : std::string();
  auto inserted                                                = tx.connection()(sqlpp::postgresql::insert_into(table)
                                    .set(table.playerId       = static_cast<std::int64_t>(method.player_id().value()),
                                         table.pspId          = enumColumn(method.psp_id()),
                                         table.data           = std::string(method.data().value()),
                                         table.paymentAccount = account)
                                    .returning(sqlpp::all_of(table)));
  const Outcome<std::optional<PlayerPaymentMethodData>> stored = firstOf<PlayerPaymentMethodData>(inserted,
                                                                                                  [](const auto& row)
                                                                                                  {
                                                                                                    return methodOf(row);
                                                                                                  });
  if (!stored.ok())
  {
    return Outcome<PlayerPaymentMethodData>::fail(*stored.failure);
  }
  if (!*stored.value)
  {
    return Outcome<PlayerPaymentMethodData>::fail(internal("player_payment_method insert returned no row"));
  }
  return Outcome<PlayerPaymentMethodData>::of(**stored.value);
}

} // namespace

Outcome<std::optional<PlayerPaymentMethodData>> paymentMethod(BillingTx& tx, const billing_api::PlayerPaymentMethodId& id) noexcept
{
  return run<std::optional<PlayerPaymentMethodData>>(tx,
                                                     [&tx, &id]()
                                                     {
                                                       const db::billing::PlayerPaymentMethod table{};
                                                       auto result =
                                                         tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == id.value()));
                                                       return firstOf<PlayerPaymentMethodData>(result,
                                                                                               [](const auto& row)
                                                                                               {
                                                                                                 return methodOf(row);
                                                                                               });
                                                     });
}

Outcome<std::vector<PlayerPaymentMethodData>> paymentMethods(BillingTx& tx, const billing_api::PlayerId& player) noexcept
{
  return run<std::vector<PlayerPaymentMethodData>>(tx,
                                                   [&tx, &player]()
                                                   {
                                                     const db::billing::PlayerPaymentMethod table{};
                                                     auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table))
                                                                                     .from(table)
                                                                                     .where(table.playerId == static_cast<std::int64_t>(player.value()))
                                                                                     .order_by(table.createdAt.asc(), table.id.asc()));
                                                     return allOf<PlayerPaymentMethodData>(result,
                                                                                           [](const auto& row)
                                                                                           {
                                                                                             return methodOf(row);
                                                                                           });
                                                   });
}

Outcome<PlayerPaymentMethodData> savePaymentMethod(BillingTx& tx, const NewPlayerPaymentMethodData& method) noexcept
{
  return run<PlayerPaymentMethodData>(tx,
                                      [&tx, &method]()
                                      {
                                        const db::billing::PlayerPaymentMethod table{};
                                        const std::string account = method.payment_account() ? std::string(method.payment_account()->value()) : std::string();
                                        // TODO(billing): two concurrent saves of one new account both miss the select and the second insert breaks
                                        // the unique key (an Internal failure); today's code swallowed that error (PPM:171-204).
                                        auto found = tx.connection()(sqlpp::select(sqlpp::all_of(table))
                                                                       .from(table)
                                                                       .where(table.playerId == static_cast<std::int64_t>(method.player_id().value()) &&
                                                                              table.pspId == enumColumn(method.psp_id()) && table.paymentAccount == account)
                                                                       .order_by(table.id.asc())
                                                                       .limit(1U));
                                        return foundOrInserted(tx, found, method);
                                      });
}

Outcome<PlayerPaymentMethodData> savePaymentMethodByData(BillingTx& tx, const NewPlayerPaymentMethodData& method) noexcept
{
  return run<PlayerPaymentMethodData>(tx,
                                      [&tx, &method]()
                                      {
                                        const db::billing::PlayerPaymentMethod table{};
                                        auto found = tx.connection()(sqlpp::select(sqlpp::all_of(table))
                                                                       .from(table)
                                                                       .where(table.playerId == static_cast<std::int64_t>(method.player_id().value()) &&
                                                                              table.pspId == enumColumn(method.psp_id()) &&
                                                                              table.data == std::string(method.data().value()))
                                                                       .order_by(table.id.asc())
                                                                       .limit(1U));
                                        return foundOrInserted(tx, found, method);
                                      });
}

Outcome<std::vector<KycCardData>> kycCards(BillingTx& tx, const billing_api::PlayerId& player) noexcept
{
  return run<std::vector<KycCardData>>(tx,
                                       [&tx, &player]()
                                       {
                                         const db::billing::KycAmlCard table{};
                                         auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table))
                                                                         .from(table)
                                                                         .where(table.playerId == static_cast<std::int64_t>(player.value()))
                                                                         .order_by(table.createdAt.asc(), table.verificationId.asc()));
                                         return allOf<KycCardData>(result,
                                                                   [](const auto& row)
                                                                   {
                                                                     return cardOf(row);
                                                                   });
                                       });
}

std::optional<BillingFailure> saveKycCard(BillingTx& tx, const KycCardData& card) noexcept
{
  return tx.guarded(
    [&tx, &card]() -> std::optional<BillingFailure>
    {
      const db::billing::KycAmlCard table{};
      tx.connection()(sqlpp::insert_into(table).set(
        table.verificationId = std::string(card.verification_id().value()),
        table.playerId       = static_cast<std::int64_t>(card.player_id().value()),
        table.cardMask       = card.card_mask() ? sqlpp::value_or_null(std::string(card.card_mask()->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
        table.ibanMask       = card.iban_mask() ? sqlpp::value_or_null(std::string(card.iban_mask()->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
        table.createdAt      = std::chrono::time_point_cast<std::chrono::microseconds>(card.created_at())));
      return std::nullopt;
    });
}

} // namespace billing::storage
