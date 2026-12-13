#pragma once

#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/types/StrongType.hpp>

#include <string_view>

namespace ledger
{

// A model built only from parts that are already valid (another model's fields, enums, words cut to
// their type): its validator can't refuse it, so a refusal is a programming error and stops the
// process (boxpp::fatal), like the generated toAncestor(). `what` names it in that message.
template<class Model>
Model certain(const boxpp::CreateResult<Model>& created, std::string_view what) noexcept;

// The same for a strong type built from a value that fits it (a RefId as an AccountRef, a player's
// id as an OwnerId): `certain(AccountRef::create(text), "an account ref")`.
template<class T>
T certain(const boxpp::ValueResult<T>& created, std::string_view what) noexcept;

} // namespace ledger

#include "ledger/core/Certain.tpp"
