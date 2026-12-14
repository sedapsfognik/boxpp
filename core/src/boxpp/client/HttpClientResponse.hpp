#pragma once

#include <cstdint>
#include <map>
#include <string>

namespace boxpp
{

/// Raw HTTP response returned by HttpTransport.
struct HttpClientResponse
{
  std::int32_t statusCode = 0;
  std::string contentType;
  std::string body;
  /// The response's headers by lower-cased name (the last one of a repeated header); a redirect's
  /// Location is here, since the transport doesn't follow redirects.
  std::map<std::string, std::string> headers;
};

} // namespace boxpp
