#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/adapters/http/PistacheFormDataReader.hpp>
#include <boxpp/adapters/http/PistacheHeaderReader.hpp>
#include <boxpp/adapters/http/UrlParamsReader.hpp>
#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/service/ModelFromJson.hpp>
#include <boxpp/service/http/HttpRequestValidation.hpp>

namespace boxpp
{

template<typename HeaderModel>
bool validateHttpHeaders(const HeaderModel& headers, const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept
{
  const std::optional<std::string> error = headers.validate(PistacheHeaderReader(req.headers()));
  if (error)
  {
    detail::rejectHttpInput(res, "Header", "header", *error);
    return false;
  }
  return true;
}

template<typename Model, typename Validator>
std::shared_ptr<Model> parseJsonBody(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept
{
  const CreateResult<Model> body = modelFromJson<Model, Validator>(req.body());
  if (body.error)
  {
    detail::rejectHttpBody(res, *body.error);
    return nullptr;
  }
  return body.model;
}

template<typename Model, typename Validator>
std::optional<std::vector<std::shared_ptr<Model>>> parseJsonListBody(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept
{
  const std::optional<std::vector<std::unique_ptr<IDataReader>>> readers = detail::readJsonListBody(req, res);
  if (!readers)
  {
    return std::nullopt;
  }
  std::vector<std::shared_ptr<Model>> items;
  items.reserve(readers->size());
  std::uint64_t index = 0; // the element's index, for the error
  for (const std::unique_ptr<IDataReader>& reader : *readers)
  {
    const CreateResult<Model> item =
      reader ? Validator::template create<IDataReader>(*reader) : CreateResult<Model>{nullptr, std::string("the element could not be read")};
    if (item.error)
    {
      detail::rejectHttpBody(res, "[" + std::to_string(index) + "] " + *item.error);
      return std::nullopt;
    }
    items.push_back(item.model);
    ++index;
  }
  return items;
}

template<typename Model, typename Validator>
std::shared_ptr<Model> validateHttpQuery(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::string& pathPattern) noexcept
{
  UrlParamsReader reader(pathPattern, req.path(), req.queryString());
  const CreateResult<Model> query = Validator::create(reader);
  if (query.error)
  {
    detail::rejectHttpInput(res, "Query", "query", *query.error);
    return nullptr;
  }
  return query.model;
}

template<typename Model, typename Validator>
std::shared_ptr<Model> validateHttpPathParams(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::string& pathPattern) noexcept
{
  UrlParamsReader reader(pathPattern, req.path(), req.queryString());
  const CreateResult<Model> pathParams = Validator::create(reader);
  if (pathParams.error)
  {
    detail::rejectHttpInput(res, "Path parameter", "path param", *pathParams.error);
    return nullptr;
  }
  return pathParams.model;
}

template<typename Model, typename Validator>
std::shared_ptr<Model> validateHttpMultipart(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept
{
  PistacheFormDataReader reader(req.formData());
  const CreateResult<Model> multipart = Validator::create(reader);
  if (multipart.error)
  {
    detail::rejectHttpInput(res, "Multipart", "multipart", *multipart.error);
    return nullptr;
  }
  return multipart.model;
}

} // namespace boxpp
