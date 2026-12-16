#pragma once

#include "generated/cpp/models/storage/PlayerPaymentMethodData.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>

namespace billing::storage
{

// The one `billing` table its model can't read with boxpp's generic readers
// (<boxpp/service/storage/postgres/PostgresRows.hpp>, which read every other table):
// player_payment_method's payment_account is today's NOT NULL DEFAULT '' column, where '' means no
// account, and PaymentAccount refuses an empty text. A row its model refuses is Corrupt. Called only
// inside BillingTx's queries (boxpp::SqlTransaction::run), which catch what sqlpp11 throws.

template<typename Row>
boxpp::StorageResult<PlayerPaymentMethodData> paymentMethodOf(const Row& row);

/// Every row of a result through `read`, in its order; the first broken row fails them all.
template<typename Data, typename Result, typename Read>
boxpp::StorageResult<std::vector<Data>> allOf(Result& result, const Read& read);

/// The first row of a result through `read`, std::nullopt when there is none.
template<typename Data, typename Result, typename Read>
boxpp::StorageResult<std::optional<Data>> firstOf(Result& result, const Read& read);

} // namespace billing::storage

#include "billing/storage/detail/BillingRows.tpp"
