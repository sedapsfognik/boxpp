#pragma once

#include "generated/cpp/enums/PaymentMethodStatusConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodDataValidator.hpp"

#include <cstdint>
#include <string>
#include <utility>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/PostgresColumns.hpp>

// `auto` in this file names only sqlpp11's types (a row).
namespace billing::storage
{

template<typename Row>
boxpp::StorageResult<PlayerPaymentMethodData> paymentMethodOf(const Row& row)
{
  const std::optional<billing_api::PlayerPaymentMethodId> id =
    boxpp::strongFromColumn<billing_api::PlayerPaymentMethodId>(static_cast<std::int64_t>(row.id.value()));
  const std::optional<billing_api::PlayerId> player =
    row.playerId.value() < 1 ? std::nullopt : boxpp::strongFromColumn<billing_api::PlayerId>(static_cast<std::uint64_t>(row.playerId.value()));
  const std::optional<billing_api::PspId> psp       = boxpp::enumFromColumn<billing_api::PspId>(row.pspId.value());
  const std::optional<billing_api::PspPayload> data = boxpp::strongFromColumn<billing_api::PspPayload>(std::string(row.data.value()));
  const std::string accountText                     = std::string(row.paymentAccount.value());
  // Today's column is NOT NULL DEFAULT '': an empty account is no account.
  const std::optional<billing_api::PaymentAccount> account =
    accountText.empty() ? std::nullopt : boxpp::strongFromColumn<billing_api::PaymentAccount>(accountText);
  const std::optional<billing_api::PaymentMethodStatus> status = boxpp::enumFromColumn<billing_api::PaymentMethodStatus>(row.paymentMethodStatusId.value());
  if (!id || !player || !psp || !data || (!accountText.empty() && !account) || !status)
  {
    return boxpp::StorageResult<PlayerPaymentMethodData>::fail(boxpp::StorageFault::Corrupt,
                                                               "player_payment_method row " + std::to_string(row.id.value()) + " breaks its model");
  }

  const boxpp::CreateResult<PlayerPaymentMethodData> made = PlayerPaymentMethodDataValidator::create({
    .id                       = *id,
    .player_id                = *player,
    .psp_id                   = *psp,
    .data                     = *data,
    .payment_account          = account,
    .payment_method_status_id = *status,
    .created_at               = row.createdAt.value(),
  });
  if (!made.model)
  {
    return boxpp::StorageResult<PlayerPaymentMethodData>::fail(boxpp::StorageFault::Corrupt,
                                                               "player_payment_method row " + std::to_string(row.id.value()) + ": " + made.error.value_or(""));
  }

  return boxpp::StorageResult<PlayerPaymentMethodData>::of(*made.model);
}

template<typename Data, typename Result, typename Read>
boxpp::StorageResult<std::vector<Data>> allOf(Result& result, const Read& read)
{
  std::vector<Data> rows;
  for (const auto& row : result)
  {
    boxpp::StorageResult<Data> data = read(row);
    if (!data.ok())
    {
      return boxpp::StorageResult<std::vector<Data>>::fail(boxpp::failureOf(data));
    }

    rows.push_back(std::move(*data.value));
  }

  return boxpp::StorageResult<std::vector<Data>>::of(std::move(rows));
}

template<typename Data, typename Result, typename Read>
boxpp::StorageResult<std::optional<Data>> firstOf(Result& result, const Read& read)
{
  for (const auto& row : result)
  {
    boxpp::StorageResult<Data> data = read(row);
    if (!data.ok())
    {
      return boxpp::StorageResult<std::optional<Data>>::fail(boxpp::failureOf(data));
    }

    return boxpp::StorageResult<std::optional<Data>>::of(std::move(*data.value));
  }

  return boxpp::StorageResult<std::optional<Data>>::of(std::nullopt);
}

} // namespace billing::storage
