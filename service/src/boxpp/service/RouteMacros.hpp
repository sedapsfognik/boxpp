#pragma once

// The macros every handler macro uses (HttpRouteMacros.hpp, WsRouteMacros.hpp, RmqRouteMacros.hpp,
// TgRouteMacros.hpp, ChronRouteMacros.hpp). Internal: endpoint files never use them directly.

// BOXPP_CONCAT(a, b) pastes a and b after expanding both: BOXPP_CONCAT(HttpRouteHelper_, __LINE__)
// is HttpRouteHelper_42. A handler macro names what it declares after the line it is used on, and
// reads what the generated endpoint header defines for the current endpoint
// (BOXPP_CONCAT(BOXPP_ENDPOINT_, BOXPP_CONCAT(BOXPP_CURRENT_ENDPOINT, _ROUTE)) is
// BOXPP_ENDPOINT_handleGetNotes_ROUTE).
#define BOXPP_CONCAT_INNER(a, b) a##b
#define BOXPP_CONCAT(a, b) BOXPP_CONCAT_INNER(a, b)

// BOXPP_PASS_<kind> is the name of a validated parameter inside a handler: the kind itself
// (BOXPP_HTTP(Service, Note, body) gives the handler a parameter `body`). Only these kinds exist:
// a handler macro with another kind does not compile.
#define BOXPP_PASS_headers headers
#define BOXPP_PASS_body body
#define BOXPP_PASS_items items
#define BOXPP_PASS_multipart multipart
#define BOXPP_PASS_query query
#define BOXPP_PASS_pathParams pathParams
#define BOXPP_PASS_request request
