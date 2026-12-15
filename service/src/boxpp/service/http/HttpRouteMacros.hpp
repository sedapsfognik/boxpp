#pragma once

// BOXPP_HTTP — the handler of one HTTP endpoint (`http/<server>/<method>/<path>` in the spec).
//
// The server, method and path come from the included endpoint header; the macro lists only the
// handler's parameters, each written like a C++ parameter, its model and its kind: first the
// service, `MyService& service` (the class the team writes, the one entry point to the business
// logic), then `Model kind`, the kind one of body | items | headers | query | multipart |
// pathParams | request. `items` is a list body (`json::array<Model>`), passed as a vector of
// models; `request` is the request as received (boxpp::HttpRequest: the raw body, every header,
// the form fields), for what a model can't carry, such as a webhook signed over its exact bytes.
// It is not validated, and goes right after the service:
// BOXPP_HTTP(MyService, MyService& service, boxpp::HttpRequest request, Hook body). Up to four
// parameters after the service, validated in the order written; another word for the kind
// doesn't compile.
//
//   #include "generated/cpp/service/MyService/endpoints/HttpAdminGetNotesPublicId.hpp"
//   #include "MyService.hpp"
//   BOXPP_HTTP(MyService, MyService& service, NoteHeaders headers, NoteRef query)
//   {
//     return Result::of(service.findNote(query->public_id()));   // Result: the endpoint's statuses
//   }
//
// Each request runs authorization → validation (400 on failure) → the timed handler → the
// response; a `query` model also receives the path parameters ({name} in the spec's path).

#include <memory>
#include <optional>
#include <string>
#include <vector>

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
  static_assert(!BOXPP_HTTP_CURRENT_REQUEST_ARRAY, "the spec's body is a list (`array<Model>`): take it as `items`, BOXPP_HTTP(S, S& service, Model items)");  \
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

// The handler on the current line: a plain function, file-local (`static`: a definition that
// follows the macro can't be inside an unnamed namespace), named after the line.
#define BOXPP_HTTP_HANDLER_ BOXPP_CONCAT(httpHandler_, __LINE__)

// BOXPP_HTTP_DEFINE_(ServiceType, ServiceParameter, serviceKind, PARAMETERS, VALIDATION, ARGUMENTS) is
// every arity of BOXPP_HTTP: ServiceParameter and serviceKind the service parameter as written
// (`MyService&`, `service`), PARAMETERS the handler's parenthesized parameter list, VALIDATION the
// validation of each parameter, ARGUMENTS the parenthesized arguments of the handler's call. It
// expands to, in order:
//   1. the check of the service parameter (RouteMacros.hpp, BOXPP_CHECK_SERVICE_) and `Result`, the
//      endpoint's generated result class, which the handler body answers with;
//   2. the declaration of the handler, `static Result httpHandler_<line> PARAMETERS`;
//   3. a constant whose initialiser registers the endpoint for the generated base of ServiceType
//      (boxpp::registerRoute<ServiceType::GeneratedBase>): its server, method and path from the
//      endpoint header, and a route function that runs authorization → validation → the handler
//      on the service cast to ServiceType (boxpp::callHttpHandler, which times it, guards it and
//      sends its Result);
//   4. the start of the handler's definition: the braces after the macro are its body.
#define BOXPP_HTTP_DEFINE_(ServiceType, ServiceParameter, serviceKind, PARAMETERS, VALIDATION, ARGUMENTS)                                                      \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  BOXPP_CHECK_SERVICE_(ServiceType, ServiceParameter, serviceKind)                                                                                             \
  using Result = BOXPP_HTTP_CURRENT_RESULT; /* the handler body answers Result::of(…), Result::ok(…) */                                                        \
  }                                                                                                                                                            \
  static BOXPP_HTTP_CURRENT_RESULT BOXPP_HTTP_HANDLER_ PARAMETERS;                                                                                             \
  namespace                                                                                                                                                    \
  {                                                                                                                                                            \
  [[maybe_unused]] const bool BOXPP_CONCAT(httpRouteRegistered_, __LINE__) = boxpp::registerRoute<ServiceType::GeneratedBase>(boxpp::HttpRoute{                \
    .server = BOXPP_HTTP_CURRENT_SERVER,                                                                                                                       \
    .method = BOXPP_HTTP_CURRENT_METHOD,                                                                                                                       \
    .path   = BOXPP_HTTP_CURRENT_ROUTE,                                                                                                                        \
    .handler =                                                                                                                                                 \
      [](boxpp::BaseService& service, const boxpp::HttpRequest& req, Pistache::Http::ResponseWriter res)                                                       \
    {                                                                                                                                                          \
      BOXPP_HTTP_CURRENT_AUTH_CHECK(req, res, (&service))                                                                                                      \
      VALIDATION                                                                                                                                               \
      boxpp::callHttpHandler<BOXPP_HTTP_CURRENT_RESULT>(req,                                                                                                   \
                                                        res,                                                                                                   \
                                                        [&]()                                                                                                  \
                                                        {                                                                                                      \
                                                          return BOXPP_HTTP_HANDLER_ ARGUMENTS;                                                                \
                                                        });                                                                                                    \
    },                                                                                                                                                         \
  });                                                                                                                                                          \
  }                                                                                                                                                            \
  BOXPP_HTTP_CURRENT_RESULT BOXPP_HTTP_HANDLER_ PARAMETERS

// The service parameter, and the service as the route passes it (the BaseService the route gets,
// cast to the class the team writes: the only class a service is constructed as).
#define BOXPP_HTTP_SERVICE_PARAM_(ServiceType) [[maybe_unused]] ServiceType& service
#define BOXPP_HTTP_SERVICE_ARG_(ServiceType) static_cast<ServiceType&>(service)

#define BOXPP_HTTP_PAIRS_0_(ServiceType, sm, sk)                                                                                                               \
  BOXPP_HTTP_DEFINE_(ServiceType, sm, sk, (BOXPP_HTTP_SERVICE_PARAM_(ServiceType)), , (BOXPP_HTTP_SERVICE_ARG_(ServiceType)))
#define BOXPP_HTTP_PAIRS_1_(ServiceType, sm, sk, m1, k1)                                                                                                       \
  BOXPP_HTTP_DEFINE_(ServiceType,                                                                                                                              \
                     sm,                                                                                                                                       \
                     sk,                                                                                                                                       \
                     (BOXPP_HTTP_SERVICE_PARAM_(ServiceType), BOXPP_HTTP_PARAM_(m1, k1)),                                                                      \
                     BOXPP_HTTP_VALIDATE_##k1(m1),                                                                                                             \
                     (BOXPP_HTTP_SERVICE_ARG_(ServiceType), BOXPP_PASS_##k1))
#define BOXPP_HTTP_PAIRS_2_(ServiceType, sm, sk, m1, k1, m2, k2)                                                                                               \
  BOXPP_HTTP_DEFINE_(ServiceType,                                                                                                                              \
                     sm,                                                                                                                                       \
                     sk,                                                                                                                                       \
                     (BOXPP_HTTP_SERVICE_PARAM_(ServiceType), BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2)),                                           \
                     BOXPP_HTTP_VALIDATE_##k1(m1) BOXPP_HTTP_VALIDATE_##k2(m2),                                                                                \
                     (BOXPP_HTTP_SERVICE_ARG_(ServiceType), BOXPP_PASS_##k1, BOXPP_PASS_##k2))
#define BOXPP_HTTP_PAIRS_3_(ServiceType, sm, sk, m1, k1, m2, k2, m3, k3)                                                                                       \
  BOXPP_HTTP_DEFINE_(ServiceType,                                                                                                                              \
                     sm,                                                                                                                                       \
                     sk,                                                                                                                                       \
                     (BOXPP_HTTP_SERVICE_PARAM_(ServiceType), BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2), BOXPP_HTTP_PARAM_(m3, k3)),                \
                     BOXPP_HTTP_VALIDATE_##k1(m1) BOXPP_HTTP_VALIDATE_##k2(m2) BOXPP_HTTP_VALIDATE_##k3(m3),                                                   \
                     (BOXPP_HTTP_SERVICE_ARG_(ServiceType), BOXPP_PASS_##k1, BOXPP_PASS_##k2, BOXPP_PASS_##k3))
#define BOXPP_HTTP_PAIRS_4_(ServiceType, sm, sk, m1, k1, m2, k2, m3, k3, m4, k4)                                                                               \
  BOXPP_HTTP_DEFINE_(                                                                                                                                          \
    ServiceType,                                                                                                                                               \
    sm,                                                                                                                                                        \
    sk,                                                                                                                                                        \
    (BOXPP_HTTP_SERVICE_PARAM_(ServiceType), BOXPP_HTTP_PARAM_(m1, k1), BOXPP_HTTP_PARAM_(m2, k2), BOXPP_HTTP_PARAM_(m3, k3), BOXPP_HTTP_PARAM_(m4, k4)),      \
    BOXPP_HTTP_VALIDATE_##k1(m1) BOXPP_HTTP_VALIDATE_##k2(m2) BOXPP_HTTP_VALIDATE_##k3(m3) BOXPP_HTTP_VALIDATE_##k4(m4),                                       \
    (BOXPP_HTTP_SERVICE_ARG_(ServiceType), BOXPP_PASS_##k1, BOXPP_PASS_##k2, BOXPP_PASS_##k3, BOXPP_PASS_##k4))

// Each `Model kind` parameter split into its model and its kind (RouteMacros.hpp, BOXPP_SPLIT_).
#define BOXPP_HTTP_0(ServiceType, s) BOXPP_CALL_(BOXPP_HTTP_PAIRS_0_, (ServiceType, BOXPP_SPLIT_(s)))
#define BOXPP_HTTP_1(ServiceType, s, p1) BOXPP_CALL_(BOXPP_HTTP_PAIRS_1_, (ServiceType, BOXPP_SPLIT_(s), BOXPP_SPLIT_(p1)))
#define BOXPP_HTTP_2(ServiceType, s, p1, p2) BOXPP_CALL_(BOXPP_HTTP_PAIRS_2_, (ServiceType, BOXPP_SPLIT_(s), BOXPP_SPLIT_(p1), BOXPP_SPLIT_(p2)))
#define BOXPP_HTTP_3(ServiceType, s, p1, p2, p3)                                                                                                               \
  BOXPP_CALL_(BOXPP_HTTP_PAIRS_3_, (ServiceType, BOXPP_SPLIT_(s), BOXPP_SPLIT_(p1), BOXPP_SPLIT_(p2), BOXPP_SPLIT_(p3)))
#define BOXPP_HTTP_4(ServiceType, s, p1, p2, p3, p4)                                                                                                           \
  BOXPP_CALL_(BOXPP_HTTP_PAIRS_4_, (ServiceType, BOXPP_SPLIT_(s), BOXPP_SPLIT_(p1), BOXPP_SPLIT_(p2), BOXPP_SPLIT_(p3), BOXPP_SPLIT_(p4)))

// BOXPP_HTTP(Service, Service& service[, Model kind]...): up to four parameters after the service,
// the form picked by their number. The service alone (no service parameter) picks
// BOXPP_HTTP_ARITY_ERROR_, which does not exist: a compile error.
#define BOXPP_HTTP_PICK_(_1, _2, _3, _4, _5, _6, NAME, ...) NAME
#define BOXPP_HTTP(...)                                                                                                                                        \
  BOXPP_HTTP_PICK_(__VA_ARGS__, BOXPP_HTTP_4, BOXPP_HTTP_3, BOXPP_HTTP_2, BOXPP_HTTP_1, BOXPP_HTTP_0, BOXPP_HTTP_ARITY_ERROR_)(__VA_ARGS__)
