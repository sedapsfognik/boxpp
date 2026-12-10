#pragma once

// The Pistache types a generated service class names in its handler
// declarations. Declaring them is enough there; the endpoint files, which call
// them, include <boxpp/service/HttpRoutes.hpp> (and so <pistache/router.h>).
// Pistache declares them the same way (pistache/http.h, pistache/router.h).
namespace Pistache::Http
{
class ResponseWriter;
} // namespace Pistache::Http

namespace Pistache::Rest
{
class Request;
} // namespace Pistache::Rest
