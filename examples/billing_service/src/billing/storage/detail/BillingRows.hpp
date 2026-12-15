#pragma once

#include "generated/cpp/models/storage/CountryTaxData.hpp"
#include "generated/cpp/models/storage/EventOutboxData.hpp"
#include "generated/cpp/models/storage/KycCardData.hpp"
#include "generated/cpp/models/storage/LedgerPostingData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodData.hpp"
#include "generated/cpp/models/storage/PspData.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/Outcome.hpp>

namespace billing::storage
{

// sqlpp11 rows of the `billing` tables as their generated models, through the models' validators. A
// row its model refuses (a bug, or a write around billing) is an Internal failure. Called only from
// inside BillingTx's queries (boxpp::SqlTransaction::run), which catch what sqlpp11 throws.

/// A text column that may be NULL, as an optional strong type (NULL or a value the type refuses).
template<typename Strong, typename Field>
std::optional<Strong> optionalText(const Field& field);

/// The same, setting `broken` when the type refuses a value that isn't NULL.
template<typename Strong, typename Field>
std::optional<Strong> optionalText(const Field& field, bool& broken);

template<typename Row>
boxpp::Outcome<PaymentTransactionData> paymentTransactionOf(const Row& row);

template<typename Row>
boxpp::Outcome<LedgerPostingData> ledgerPostingOf(const Row& row);

template<typename Row>
boxpp::Outcome<EventOutboxData> eventOutboxOf(const Row& row);

template<typename Row>
boxpp::Outcome<PspData> pspOf(const Row& row);

template<typename Row>
boxpp::Outcome<PspHintsData> pspHintsOf(const Row& row);

template<typename Row>
boxpp::Outcome<CountryTaxData> countryTaxOf(const Row& row);

template<typename Row>
boxpp::Outcome<PlayerPaymentMethodData> paymentMethodOf(const Row& row);

template<typename Row>
boxpp::Outcome<KycCardData> kycCardOf(const Row& row);

/// Every row of a result through `read`, in its order; the first broken row fails them all.
template<typename Data, typename Result, typename Read>
boxpp::Outcome<std::vector<Data>> allOf(Result& result, const Read& read);

/// The first row of a result through `read`, std::nullopt when there is none.
template<typename Data, typename Result, typename Read>
boxpp::Outcome<std::optional<Data>> firstOf(Result& result, const Read& read);

} // namespace billing::storage

#include "billing/storage/detail/BillingRows.tpp"
