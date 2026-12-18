#pragma once

#include <string>

#include <boxpp/model/CreateResult.hpp>

namespace billing
{

/// A model as JSON text, through its validator (what billing stores in an outbox row or a
/// payment row's request/response column). A valid model always writes, so a failure is a bug.
template<typename Model, typename Validator>
std::string getJson(const Model& model) noexcept;

/// The model JSON text validates as, or why it doesn't.
template<typename Model, typename Validator>
boxpp::CreateResult<Model> getModelOfJson(const std::string& json) noexcept;

} // namespace billing

#include "logic/core/ModelJson.tpp"
