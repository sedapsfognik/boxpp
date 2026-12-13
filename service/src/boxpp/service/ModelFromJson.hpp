#pragma once

#include <string>

#include <boxpp/model/IModelValidator.hpp>

namespace boxpp
{

/// The model that the JSON text `json` validates as, or why it does not (Validator::create through
/// the JSON reader). How HTTP JSON bodies, WebSocket message data and RabbitMQ message bodies become
/// the handler's model.
template<typename Model, typename Validator>
CreateResult<Model> modelFromJson(const std::string& json) noexcept;

} // namespace boxpp

#include <boxpp/service/ModelFromJson.tpp>
