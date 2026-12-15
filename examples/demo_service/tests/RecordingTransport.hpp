#pragma once

#include "tests/RecordedRequest.hpp"

#include <chrono>
#include <map>
#include <string>

#include <boxpp/client/HttpTransport.hpp>

/// A transport that sends nothing: it remembers the last request and answers every request with
/// `reply`.
class RecordingTransport : public boxpp::HttpTransport
{
public:
  boxpp::HttpClientResponse
  get(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds timeoutMs) noexcept override;

  boxpp::HttpClientResponse
  remove(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds timeoutMs) noexcept override;

  boxpp::HttpClientResponse post(const std::string& url,
                                 const std::string& body,
                                 const std::string& contentType,
                                 const std::map<std::string, std::string>& headers,
                                 std::chrono::milliseconds timeoutMs) noexcept override;

  boxpp::HttpClientResponse put(const std::string& url,
                                const std::string& body,
                                const std::string& contentType,
                                const std::map<std::string, std::string>& headers,
                                std::chrono::milliseconds timeoutMs) noexcept override;

  boxpp::HttpClientResponse patch(const std::string& url,
                                  const std::string& body,
                                  const std::string& contentType,
                                  const std::map<std::string, std::string>& headers,
                                  std::chrono::milliseconds timeoutMs) noexcept override;

  RecordedRequest last            = {};
  boxpp::HttpClientResponse reply = {200, "application/json", "{}", {}};

private:
  boxpp::HttpClientResponse record(const std::string& method,
                                   const std::string& url,
                                   const std::string& body,
                                   const std::string& contentType,
                                   const std::map<std::string, std::string>& headers) noexcept;
};
