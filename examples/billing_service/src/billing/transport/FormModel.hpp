#pragma once

#include <map>
#include <string>

#include <boxpp/model/CreateResult.hpp>

namespace billing
{

/// A provider's form fields (already decoded the way the provider encodes them) validated into its
/// model, through boxpp's form reader: the same validation as any other body, so a form webhook's
/// handler works on a model like every other handler.
template<typename Model, typename Validator>
boxpp::CreateResult<Model> formModel(const std::map<std::string, std::string>& fields) noexcept;

} // namespace billing

#include "billing/transport/FormModel.tpp"
