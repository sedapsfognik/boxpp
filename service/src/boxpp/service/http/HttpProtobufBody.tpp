#pragma once

#include <memory>

#include <boxpp/adapters/protobuf/ProtobufMessageReader.hpp>
#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/service/http/HttpProtobufBody.hpp>
#include <boxpp/service/http/HttpRequestValidation.hpp>
#include <boxpp/service/http/HttpSending.hpp>

namespace boxpp
{

template<typename Model, typename Validator, typename ProtoMessage>
std::shared_ptr<Model> parseProtobufBody(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept
{
  ProtoMessage message;
  if (!message.ParseFromString(req.body()))
  {
    sendHttpError(res, Pistache::Http::Code::Bad_Request, "Failed to parse protobuf request body");
    return nullptr;
  }
  ProtobufMessageReader reader(message);
  const CreateResult<Model> body = Validator::create(reader);
  if (body.error)
  {
    detail::rejectHttpBody(res, *body.error);
    return nullptr;
  }
  return body.model;
}

} // namespace boxpp
