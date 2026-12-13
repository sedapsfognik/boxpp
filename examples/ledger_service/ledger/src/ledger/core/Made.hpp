#pragma once

#include "ledger/core/Result.hpp"

#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/types/StrongType.hpp>

namespace ledger
{

// A generated model from its validator's answer, as a Result: the model by value, or the
// validator's words. The one bridge from boxpp's CreateResult to the ledger's results:
//   const auto draft = made(JournalEntryDraftValidator::create({ .template_id = …, … }));
template<class Model>
Result<Model> made(const boxpp::CreateResult<Model>& created) noexcept;

// The same for a strong type: `made(PositiveCents::create(amount))`.
template<class T>
Result<T> made(const boxpp::ValueResult<T>& created) noexcept;

} // namespace ledger

#include "ledger/core/Made.tpp"
