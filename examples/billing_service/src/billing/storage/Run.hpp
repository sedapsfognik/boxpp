#pragma once

#include "billing/core/Outcome.hpp"
#include "billing/storage/BillingTx.hpp"

namespace billing::storage
{

/// `work` (sqlpp11 queries returning an Outcome<T>) through the tx's sqlpp11 boundary: what it
/// throws becomes the Outcome's BillingFailure. Every query function of billing/storage runs its queries so.
template<typename T, typename Work>
Outcome<T> run(BillingTx& tx, const Work& work) noexcept;

} // namespace billing::storage

#include "billing/storage/Run.tpp"
