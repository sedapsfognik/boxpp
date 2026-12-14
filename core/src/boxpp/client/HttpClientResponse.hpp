#pragma once

#include <cstdint>
#include <string>

namespace boxpp
{

/// Raw HTTP response returned by IHttpTransport.
struct HttpClientResponse
{
  std::int32_t statusCode = 0;
  std::string contentType;
  std::string body;
};

} // namespace boxpp
