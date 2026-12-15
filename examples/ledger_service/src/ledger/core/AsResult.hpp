#pragma once

#include "ledger/core/Result.hpp"

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/types/ValueResult.hpp>

namespace ledger
{

// A generated model from its validator's answer, as a Result: the model by value, or the
// validator's words. The one bridge from boxpp's CreateResult to the ledger's results:
//   const Result<JournalEntryDraft> draft = asResult(JournalEntryDraftValidator::create({ .operation_id = …, … }));
template<class Model>
Result<Model> asResult(const boxpp::CreateResult<Model>& created) noexcept;

// The same for a strong type: `asResult(PositiveCents::create(amount))`.
template<class T>
Result<T> asResult(const boxpp::ValueResult<T>& created) noexcept;

} // namespace ledger

#include "ledger/core/AsResult.tpp"
