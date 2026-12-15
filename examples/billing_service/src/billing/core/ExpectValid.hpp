#pragma once

#include <memory>

#include <boxpp/model/CreateResult.hpp>

#include <string_view>

namespace billing
{

/// The model built only from valid parts: its validator can't refuse it, so a refusal is a bug
/// (boxpp::fatal, naming `what`). One built from input is checked by its caller instead.
template<typename Model>
Model expectValid(const boxpp::CreateResult<Model>& made, std::string_view what) noexcept;

} // namespace billing

#include "billing/core/ExpectValid.tpp"
