#pragma once

// The Pistache types a generated service class names in its handler
// declarations. Declaring them is enough there; the endpoint files, which call
// them, include <boxpp/service/http/HttpRouteMacros.hpp> (and so <pistache/http.h>).
// Pistache declares them the same way (pistache/http.h, pistache/router.h).
namespace Pistache::Http // NOLINT(readability-identifier-naming): Pistache's own names
{
class ResponseWriter;
} // namespace Pistache::Http

namespace Pistache::Rest // NOLINT(readability-identifier-naming): Pistache's own names
{
class Request;
} // namespace Pistache::Rest
