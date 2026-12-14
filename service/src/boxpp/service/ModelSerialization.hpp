#pragma once

#include <string>

#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/model/WriteResult.hpp>

#include <string_view>

namespace boxpp
{

/// `model` written as `mimeType`: the text, or the error ("Serialization error: …"). JSON goes
/// through the registered JSON writer; another MIME type (protobuf) through the validator. A list
/// response (`std::vector<Element>`, `array<Element>` in the spec) is a JSON list, each element
/// written by Validator (the validator of Element).
///
/// Used by every handler result that sends a model: the generated HTTP `Result`, WsResult and
/// RmqResult.
template<typename Model, typename Validator>
WriteResult<std::string> serializeModel(const Model& model, std::string_view mimeType) noexcept;

} // namespace boxpp

#include <boxpp/service/ModelSerialization.tpp>
