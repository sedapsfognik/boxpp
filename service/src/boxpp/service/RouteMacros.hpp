#pragma once

// The macros every handler macro uses (HttpRouteMacros.hpp, WsRouteMacros.hpp, RmqRouteMacros.hpp,
// TgRouteMacros.hpp, ChronRouteMacros.hpp). Internal: endpoint files never use them directly.

#include <type_traits>

// BOXPP_CONCAT(a, b) pastes a and b after expanding both: BOXPP_CONCAT(httpHandler_, __LINE__)
// is httpHandler_42. A handler macro names what it declares after the line it is used on, and
// reads what the generated endpoint header defines for the current endpoint
// (BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _ROUTE)) is
// BOXPP_ENDPOINT_handleGetNotes_ROUTE).
#define BOXPP_CONCAT_INNER(a, b) a##b
#define BOXPP_CONCAT(a, b) BOXPP_CONCAT_INNER(a, b)

// BOXPP_PASS_<kind> is the name of a validated parameter inside a handler: the kind itself
// (BOXPP_HTTP(S, S& service, Note body) gives the handler a parameter `body`). Only these kinds exist:
// a handler macro with another kind does not compile.
#define BOXPP_PASS_headers headers
#define BOXPP_PASS_body body
#define BOXPP_PASS_items items
#define BOXPP_PASS_multipart multipart
#define BOXPP_PASS_query query
#define BOXPP_PASS_pathParams pathParams
#define BOXPP_PASS_request request

// Every handler macro takes its parameters written like C++ ones, `Model kind`, the service first
// (BOXPP_HTTP(MyService, MyService& service, Note body),
// BOXPP_TG_MESSAGE(MyService, MyService& service, boxpp::TgMessage msg, Echo model)).
// BOXPP_SPLIT_(Model kind) is `Model, kind`: the kind, the parameter's last word, is pasted onto
// _BOXPP_KIND, which expands to a comma and the kind. Only these kinds have one, so another word
// leaves the parameter whole and the handler macro gets too few arguments; each transport's macro
// then checks that the kind is one it takes.
#define headers_BOXPP_KIND , headers
#define body_BOXPP_KIND , body
#define items_BOXPP_KIND , items
#define multipart_BOXPP_KIND , multipart
#define query_BOXPP_KIND , query
#define pathParams_BOXPP_KIND , pathParams
#define request_BOXPP_KIND , request
#define service_BOXPP_KIND , service
#define msg_BOXPP_KIND , msg
#define model_BOXPP_KIND , model
#define BOXPP_SPLIT_(parameter) parameter##_BOXPP_KIND
// BOXPP_CALL_(macro, (arguments)) calls `macro` once the arguments are expanded, so the commas
// BOXPP_SPLIT_ made separate them.
#define BOXPP_CALL_(macro, arguments) macro arguments

// Every handler's first parameter is the service it belongs to, `MyService& service` (the class the
// team writes, derived from the generated MyServiceBase): the handler is a plain function and
// reaches the business logic through it. BOXPP_CHECK_SERVICE_ checks, in the handler macro, that
// the parameter is the macro's ServiceType& and that its kind (its name) is `service`:
// BOXPP_SERVICE_KIND_<kind> exists only for `service`, so another name doesn't compile.
#define BOXPP_SERVICE_KIND_service true
#define BOXPP_CHECK_SERVICE_(ServiceType, ServiceParameter, serviceKind)                                                                                       \
  static_assert(BOXPP_SERVICE_KIND_##serviceKind && std::is_same_v<ServiceParameter, ServiceType&>,                                                            \
                "a handler's first parameter is its service, `" #ServiceType "& service`");
