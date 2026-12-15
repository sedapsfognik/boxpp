#pragma once

// BOXPP_HTTP — the handler of one HTTP endpoint (`http/<server>/<method>/<path>` in the spec).
//
// The server, method and path come from the included endpoint header; the macro lists only the
// handler's parameters, each written like a C++ parameter, its model and its kind:
// `Model kind`, the kind one of body | items | headers | query | multipart | pathParams | request.
// `items` is a list body (`json::array<Model>`), passed as a vector of models; `request` is the
// request as received (boxpp::HttpRequest: the raw body, every header, the form fields), for what a
// model can't carry, such as a webhook signed over its exact bytes. It is not validated, and goes
// first: BOXPP_HTTP(MyService, boxpp::HttpRequest request, Hook body). Up to four parameters,
// validated in the order written; another word for the kind doesn't compile.
//
//   #include "generated/cpp/service/MyService/endpoints/HttpAdminGetNotesPublicId.hpp"
//   BOXPP_HTTP(MyService, NoteHeaders headers, NoteRef query)
//   {
//     return Result::ok(note);          // Result: the endpoint's declared statuses
//   }
//
// Each request runs authorization → validation (400 on failure) → the timed handler → the
// response; a `query` model also receives the path parameters ({name} in the spec's path).

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/RouteHelper.hpp>
#include <boxpp/service/RouteMacros.hpp>
#include <boxpp/service/RouteRegistry.hpp>
#include <boxpp/service/http/HttpAuthMacros.hpp>
#include <boxpp/service/http/HttpHandlerCall.hpp>
#include <boxpp/service/http/HttpRequest.hpp>
#include <boxpp/service/http/HttpRequestValidation.hpp>
#include <boxpp/service/http/HttpRoute.hpp>
#include <pistache/http.h>

#include <string_view>

// What the generated endpoint header defines for the current endpoint.
#define BOXPP_HTTP_CURRENT(suffix) BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, suffix))
#define BOXPP_HTTP_CURRENT_SERVER BOXPP_HTTP_CURRENT(_SERVER)               // the resources.http name
#define BOXPP_HTTP_CURRENT_METHOD BOXPP_HTTP_CURRENT(_METHOD)               // Pistache::Http::Method::Get
#define BOXPP_HTTP_CURRENT_ROUTE BOXPP_HTTP_CURRENT(_ROUTE)                 // the path as the router matches it, "/notes/:id"
#define BOXPP_HTTP_CURRENT_PATTERN BOXPP_HTTP_CURRENT(_PATTERN)             // the path as parameters are read from it, "/notes/{id}"
#define BOXPP_HTTP_CURRENT_RESULT BOXPP_HTTP_CURRENT(_RESULT)               // the endpoint's generated Result
#define BOXPP_HTTP_CURRENT_REQUEST_ARRAY BOXPP_HTTP_CURRENT(_REQUEST_ARRAY) // whether the body is a JSON list
// Function-like, so used with arguments: BOXPP_HTTP_CURRENT_AUTH_CHECK(req, res, service) is the
// endpoint's authorization (HttpAuthMacros.hpp, or nothing), BOXPP_HTTP_CURRENT_PARSE_BODY(Model)
// the function that reads its body (boxpp::parseJsonBody, or boxpp::parseProtobufBody).
#define BOXPP_HTTP_CURRENT_AUTH_CHECK BOXPP_HTTP_CURRENT(_AUTH_CHECK)
#define BOXPP_HTTP_CURRENT_PARSE_BODY BOXPP_HTTP_CURRENT(_PARSE_BODY)

// The type of a handler's parameter, by kind.
#define BOXPP_HTTP_PARAM_TYPE_headers(Model) const Model&
#define BOXPP_HTTP_PARAM_TYPE_body(Model) std::shared_ptr<Model>
#define BOXPP_HTTP_PARAM_TYPE_items(Model) const std::vector<std::shared_ptr<Model>>&
#define BOXPP_HTTP_PARAM_TYPE_multipart(Model) std::shared_ptr<Model>
#define BOXPP_HTTP_PARAM_TYPE_query(Model) std::shared_ptr<Model>
#define BOXPP_HTTP_PARAM_TYPE_pathParams(Model) std::shared_ptr<Model>
#define BOXPP_HTTP_PARAM_TYPE_request(Model) const Model&

// A handler's parameter: its type and its name, the kind. [[maybe_unused]]: a handler may validate
// a parameter it doesn't read (headers that only must be there).
#define BOXPP_HTTP_PARAM_(Model, kind) [[maybe_unused]] BOXPP_HTTP_PARAM_TYPE_##kind(Model) BOXPP_PASS_##kind

// The validation of one parameter, by kind (HttpRequestValidation.hpp): declares the variable the
// handler gets, named after the kind; the route returns when the request part does not validate
// (the 400 is already sent).
#define BOXPP_HTTP_VALIDATE_headers(Model)                                                                                                                     \
  Model headers;                                                                                                                                               \
  if (!boxpp::validateHttpHeaders(headers, req, res))                                                                                                          \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }

#define BOXPP_HTTP_VALIDATE_body(Model)                                                                                                                        \
  static_assert(!BOXPP_HTTP_CURRENT_REQUEST_ARRAY, "the spec's body is a list (`array<Model>`): take it as `items`, BOXPP_HTTP(Service, Model items)");        \
  const std::shared_ptr<Model> body = BOXPP_HTTP_CURRENT_PARSE_BODY(Model)(req, res);                                                                          \
  if (!body)                                                                                                                                                   \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }

#define BOXPP_HTTP_VALIDATE_items(Model)                                                                                                                       \
  static_assert(BOXPP_HTTP_CURRENT_REQUEST_ARRAY, "`items` is a list body: the spec's body must be `json::array<Model>`");                                     \
  const std::optional<std::vector<std::shared_ptr<Model>>> parsedItems = boxpp::parseJsonListBody<Model, Model##Validator>(req, res);                          \
  if (!parsedItems)                                                                                                                                            \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }                                                                                                                                                            \
  const std::vector<std::shared_ptr<Model>>& items = *parsedItems;

#define BOXPP_HTTP_VALIDATE_multipart(Model)                                                                                                                   \
  const std::shared_ptr<Model> multipart = boxpp::validateHttpMultipart<Model, Model##Validator>(req, res);                                                    \
  if (!multipart)                                                                                                                                              \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }

#define BOXPP_HTTP_VALIDATE_query(Model)                                                                                                                       \
  const std::shared_ptr<Model> query = boxpp::validateHttpQuery<Model, Model##Validator>(req, res, BOXPP_HTTP_CURRENT_PATTERN);                                \
  if (!query)                                                                                                                                                  \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }

#define BOXPP_HTTP_VALIDATE_pathParams(Model)                                                                                                                  \
  const std::shared_ptr<Model> pathParams = boxpp::validateHttpPathParams<Model, Model##Validator>(req, res, BOXPP_HTTP_CURRENT_PATTERN);                      \
  if (!pathParams)                                                                                                                                             \
  {                                                                                                                                                            \
    return;                                                                                                                                                    \
  }

// The request as received: nothing to validate; Model is boxpp::HttpRequest.
#define BOXPP_HTTP_VALIDATE_request(Model) const Model& request = req;

// BOXPP_HTTP_SPLIT_(Model kind) is `Model, kind`: the kind, the parameter's last word, is pasted
// onto _BOXPP_HTTP_KIND, which expands to a comma and the kind. Only the kinds above have one, so
// another word leaves the parameter whole and the handler macro gets too few arguments.
#define headers_BOXPP_HTTP_KIND , headers
#define body_BOXPP_HTTP_KIND , body
#define items_BOXPP_HTTP_KIND , items
#define multipart_BOXPP_HTTP_KIND , multipart
#define query_BOXPP_HTTP_KIND , query
#define pathParams_BOXPP_HTTP_KIND , pathParams
#define request_BOXPP_HTTP_KIND , request
#define BOXPP_HTTP_SPLIT_(parameter) parameter##_BOXPP_HTTP_KIND
// BOXPP_HTTP_CALL_(macro, (arguments)) calls `macro` once the arguments are expanded, so the commas
// BOXPP_HTTP_SPLIT_ made separate them.
#define BOXPP_HTTP_CALL_(macro, arguments) macro arguments

// The route helper of the handler on the current line (RouteHelper.hpp).
#define BOXPP_HTTP_HELPER_ BOXPP_CONCAT(HttpRouteHelper_, __LINE__)

// BOXPP_HTTP_DEFINE_(Service, PARAMETERS, VALIDATION, ARGUMENTS) is every arity of BOXPP_HTTP:
// PARAMETERS is the handler's parenthesized parameter list, VALIDATION the validation of each
// parameter, ARGUMENTS the parenthesized arguments of the handler's call. It expands to, in order:
//   1. HttpRouteHelper_<line>: a struct that derives from Service and declares the handler,
//      `Result handler PARAMETERS`, Result being the endpoint's generated result class;
//   2. a constant whose initialiser registers the endpoint for Service (boxpp::registerRoute): its
//      server, method and path from the endpoint header, and a route function that runs
//      authorization → validation → the handler (boxpp::callHttpHandler, which times it, guards it
//      and sends its Result);
//   3. the start of the handler's definition: the braces after the macro are its body.
#define BOXPP_HTTP_DEFINE_(ServiceType, PARAMETERS, VALIDATION, ARGUMENTS)                                                                                     \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  struct BOXPP_HTTP_HELPER_ : ServiceType                                                                                                                      \
  {                                                                                                                                                            \
    using Result = BOXPP_HTTP_CURRENT_RESULT; /* the handler body answers Result::ok(…) */                                                                     \
    Result handler PARAMETERS;                                                                                                                                 \
  };                                                                                                                                                           \
  [[maybe_unused]] const bool BOXPP_CONCAT(httpRouteRegistered_, __LINE__) = boxpp::registerRoute<ServiceType>(boxpp::HttpRoute{                               \
    .server = BOXPP_HTTP_CURRENT_SERVER,                                                                                                                       \
    .method = BOXPP_HTTP_CURRENT_METHOD,                                                                                                                       \
    .path   = BOXPP_HTTP_CURRENT_ROUTE,                                                                                                                        \
    .handler =                                                                                                                                                 \
      [](boxpp::BaseService& service, const boxpp::HttpRequest& req, Pistache::Http::ResponseWriter res)                                                       \
    {                                                                                                                                                          \
      BOXPP_HTTP_CURRENT_AUTH_CHECK(req, res, (&service))                                                                                                      \
      VALIDATION                                                                                                                                               \
      boxpp::callHttpHandler<BOXPP_HTTP_CURRENT_RESULT>(                                                                                                       \
        req,                                                                                                                                                   \
        res,                                                                                                                                                   \
        [&]()                                                                                                                                                  \
        {                                                                                                                                                      \
          return boxpp::asRouteHelper<BOXPP_HTTP_HELPER_>(static_cast<ServiceType&>(service)).handler ARGUMENTS;                                               \
        });                                                                                                                                                    \
    },                                                                                                                                                         \
  });                                                                                                                                                          \
  }                                                                                                                                                            \
  BOXPP_HTTP_CURRENT_RESULT BOXPP_HTTP_HELPER_::handler PARAMETERS

#define BOXPP_HTTP_0(ServiceType) BOXPP_HTTP_DEFINE_(ServiceType, (), , ())
#define BOXPP_HTTP_PAIRS_1_(ServiceType, m1, k1) BOXPP_HTTP_DEFINE_(ServiceType, (BOXPP_HTTP_PARAM_(m1, k1)), BOXPP_HTTP_VALIDATE_##k1(m1), (BOXPP_PASS_##k1))
#define BOXPP_HTTP_PAIRS_2_(ServiceType, m1, k1, m2, k2)                                                                                                       \
  BOXPP_HTTP_DEFINE_(ServiceType,                                                                                                                              \
                     (BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2)),                                                                                   \
                     BOXPP_HTTP_VALIDATE_##k1(m1) BOXPP_HTTP_VALIDATE_##k2(m2),                                                                                \
                     (BOXPP_PASS_##k1, BOXPP_PASS_##k2))
#define BOXPP_HTTP_PAIRS_3_(ServiceType, m1, k1, m2, k2, m3, k3)                                                                                               \
  BOXPP_HTTP_DEFINE_(ServiceType,                                                                                                                              \
                     (BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2), BOXPP_HTTP_PARAM_(m3, k3)),                                                        \
                     BOXPP_HTTP_VALIDATE_##k1(m1) BOXPP_HTTP_VALIDATE_##k2(m2) BOXPP_HTTP_VALIDATE_##k3(m3),                                                   \
                     (BOXPP_PASS_##k1, BOXPP_PASS_##k2, BOXPP_PASS_##k3))
#define BOXPP_HTTP_PAIRS_4_(ServiceType, m1, k1, m2, k2, m3, k3, m4, k4)                                                                                       \
  BOXPP_HTTP_DEFINE_(ServiceType,                                                                                                                              \
                     (BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2), BOXPP_HTTP_PARAM_(m3, k3), BOXPP_HTTP_PARAM_(m4, k4)),                             \
                     BOXPP_HTTP_VALIDATE_##k1(m1) BOXPP_HTTP_VALIDATE_##k2(m2) BOXPP_HTTP_VALIDATE_##k3(m3) BOXPP_HTTP_VALIDATE_##k4(m4),                      \
                     (BOXPP_PASS_##k1, BOXPP_PASS_##k2, BOXPP_PASS_##k3, BOXPP_PASS_##k4))

// Each `Model kind` parameter split into its model and its kind.
#define BOXPP_HTTP_1(ServiceType, p1) BOXPP_HTTP_CALL_(BOXPP_HTTP_PAIRS_1_, (ServiceType, BOXPP_HTTP_SPLIT_(p1)))
#define BOXPP_HTTP_2(ServiceType, p1, p2) BOXPP_HTTP_CALL_(BOXPP_HTTP_PAIRS_2_, (ServiceType, BOXPP_HTTP_SPLIT_(p1), BOXPP_HTTP_SPLIT_(p2)))
#define BOXPP_HTTP_3(ServiceType, p1, p2, p3)                                                                                                                  \
  BOXPP_HTTP_CALL_(BOXPP_HTTP_PAIRS_3_, (ServiceType, BOXPP_HTTP_SPLIT_(p1), BOXPP_HTTP_SPLIT_(p2), BOXPP_HTTP_SPLIT_(p3)))
#define BOXPP_HTTP_4(ServiceType, p1, p2, p3, p4)                                                                                                              \
  BOXPP_HTTP_CALL_(BOXPP_HTTP_PAIRS_4_, (ServiceType, BOXPP_HTTP_SPLIT_(p1), BOXPP_HTTP_SPLIT_(p2), BOXPP_HTTP_SPLIT_(p3), BOXPP_HTTP_SPLIT_(p4)))

// BOXPP_HTTP(Service[, Model kind]...): up to four parameters, the form picked by their number.
#define BOXPP_HTTP_PICK_(_1, _2, _3, _4, _5, NAME, ...) NAME
#define BOXPP_HTTP(...) BOXPP_HTTP_PICK_(__VA_ARGS__, BOXPP_HTTP_4, BOXPP_HTTP_3, BOXPP_HTTP_2, BOXPP_HTTP_1, BOXPP_HTTP_0)(__VA_ARGS__)
