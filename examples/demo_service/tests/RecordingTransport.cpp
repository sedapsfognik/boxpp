#include "tests/RecordingTransport.hpp"

// The timeout means nothing to a transport that sends nothing.

boxpp::HttpClientResponse RecordingTransport::get(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds) noexcept
{
  return record("GET", url, {}, {}, headers);
}

boxpp::HttpClientResponse
RecordingTransport::remove(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds) noexcept
{
  return record("DELETE", url, {}, {}, headers);
}

boxpp::HttpClientResponse RecordingTransport::post(const std::string& url,
                                                   const std::string& body,
                                                   const std::string& contentType,
                                                   const std::map<std::string, std::string>& headers,
                                                   std::chrono::milliseconds) noexcept
{
  return record("POST", url, body, contentType, headers);
}

boxpp::HttpClientResponse RecordingTransport::put(const std::string& url,
                                                  const std::string& body,
                                                  const std::string& contentType,
                                                  const std::map<std::string, std::string>& headers,
                                                  std::chrono::milliseconds) noexcept
{
  return record("PUT", url, body, contentType, headers);
}

boxpp::HttpClientResponse RecordingTransport::patch(const std::string& url,
                                                    const std::string& body,
                                                    const std::string& contentType,
                                                    const std::map<std::string, std::string>& headers,
                                                    std::chrono::milliseconds) noexcept
{
  return record("PATCH", url, body, contentType, headers);
}

boxpp::HttpClientResponse RecordingTransport::record(const std::string& method,
                                                     const std::string& url,
                                                     const std::string& body,
                                                     const std::string& contentType,
                                                     const std::map<std::string, std::string>& headers) noexcept
{
  last = RecordedRequest{
    .method      = method,
    .url         = url,
    .body        = body,
    .contentType = contentType,
    .headers     = headers,
  };

  return reply;
}
