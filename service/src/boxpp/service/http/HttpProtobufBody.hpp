#pragma once

#include <memory>

#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http.h>

namespace boxpp
{

/// `body` of an endpoint that consumes `application/x-protobuf`: the body parsed as ProtoMessage
/// (the protobuf message generated from Model's spec) and validated as Model. A body that does not
/// parse or validate gets the 400 and no model. The generated endpoint header of such an endpoint
/// picks it (`BOXPP_ENDPOINT_<op>_PARSE_BODY`) and includes this header; JSON bodies are
/// parseJsonBody's (HttpRequestValidation.hpp).
template<typename Model, typename Validator, typename ProtoMessage>
std::shared_ptr<Model> parseProtobufBody(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept;

} // namespace boxpp

#include <boxpp/service/http/HttpProtobufBody.tpp>
