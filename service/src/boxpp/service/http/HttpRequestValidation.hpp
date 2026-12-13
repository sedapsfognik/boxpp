#pragma once

// The validation step of BOXPP_HTTP (HttpRouteMacros.hpp): one function per parameter kind, each
// reading its part of the request (HttpRequest) into the handler's model. When it doesn't
// validate, the function sends the 400 (a JSON Error naming the part) and returns no model, and the
// route returns without running the handler. A protobuf body is read by parseProtobufBody
// (HttpProtobufBody.hpp).

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/adapters/IDataReader.hpp>
#include <boxpp/service/http/HttpRequest.hpp>
#include <pistache/http.h>

#include <string_view>

namespace boxpp
{

/// `headers`: validates the request's headers into the header model (HeaderModel::validate).
template<typename HeaderModel>
bool validateHttpHeaders(const HeaderModel& headers, const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept;

/// `body`: the JSON body as Model.
template<typename Model, typename Validator>
std::shared_ptr<Model> parseJsonBody(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept;

/// `items`: a list body (`json::array<Model>` in the spec), a JSON array whose every element is
/// validated as a Model. Any invalid element fails the request (the 400 names its index); an empty
/// list is valid.
template<typename Model, typename Validator>
std::optional<std::vector<std::shared_ptr<Model>>> parseJsonListBody(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept;

/// `query`: the query string and the path parameters ({name} in `pathPattern`) as one model.
template<typename Model, typename Validator>
std::shared_ptr<Model> validateHttpQuery(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::string& pathPattern) noexcept;

/// `pathParams`: the path parameters ({name} in `pathPattern`), with the query string.
template<typename Model, typename Validator>
std::shared_ptr<Model> validateHttpPathParams(const HttpRequest& req, Pistache::Http::ResponseWriter& res, const std::string& pathPattern) noexcept;

/// `multipart`: the body's `key=value&…` form fields.
template<typename Model, typename Validator>
std::shared_ptr<Model> validateHttpMultipart(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept;

namespace detail
{

// What the functions above share, compiled once.

/// Sends the 400 for a part of the request that does not validate: "<part> validation error: …",
/// logged as "[http] 400 <logged part> validation: …" when the server's log_400 is set.
void rejectHttpInput(Pistache::Http::ResponseWriter& res, std::string_view part, std::string_view loggedPart, const std::string& error) noexcept;

/// Sends the 400 for a body that does not validate: "Body validation error: …", always logged.
void rejectHttpBody(Pistache::Http::ResponseWriter& res, const std::string& error) noexcept;

/// One reader per element of a JSON list body; std::nullopt (the 400 sent) when the body is not a
/// JSON list.
std::optional<std::vector<std::unique_ptr<IDataReader>>> readJsonListBody(const HttpRequest& req, Pistache::Http::ResponseWriter& res) noexcept;

} // namespace detail

} // namespace boxpp

#include <boxpp/service/http/HttpRequestValidation.tpp>
