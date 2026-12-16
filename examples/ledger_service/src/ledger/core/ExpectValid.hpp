#pragma once

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/types/ValueResult.hpp>

#include <string_view>

namespace ledger
{

// The model a generated validator builds: AccountData for AccountDataValidator. A validator's
// CreateResult holds the model it built as a std::shared_ptr; this is the type it points to.
template<class Validator>
using ModelOf = typename decltype(Validator::CreateResult::model)::element_type;

// A model built only from parts that are already valid (another model's fields, enums, words cut to
// their type): its validator can't refuse it, so a refusal is a programming error and stops the
// process (boxpp::fatal), like the generated toAncestor(). `what` names it in that message.
template<class Model>
Model expectValid(const boxpp::CreateResult<Model>& created, std::string_view what) noexcept;

// The same for a strong type built from a value that fits it (a ExternalRefId as an AccountRef, a player's
// id as an OwnerId): `expectValid(AccountRef::create(text), "an account ref")`.
template<class T>
T expectValid(const boxpp::ValueResult<T>& created, std::string_view what) noexcept;

} // namespace ledger

#include "ledger/core/ExpectValid.tpp"
