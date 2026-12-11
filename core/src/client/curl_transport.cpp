#include <cstdint>

#include <boxpp/client/curl_transport.hpp>

namespace boxpp
{

HttpClientResponse
CurlTransport::get(const std::string& url, const std::map<std::string, std::string>& headers, const std::chrono::milliseconds timeoutMs) noexcept
{
  return perform(url, "GET", {}, {}, headers, timeoutMs);
}

HttpClientResponse
CurlTransport::remove(const std::string& url, const std::map<std::string, std::string>& headers, const std::chrono::milliseconds timeoutMs) noexcept
{
  return perform(url, "DELETE", {}, {}, headers, timeoutMs);
}

HttpClientResponse CurlTransport::put(const std::string& url,
                                      const std::string& body,
                                      const std::string& contentType,
                                      const std::map<std::string, std::string>& headers,
                                      const std::chrono::milliseconds timeoutMs) noexcept
{
  return perform(url, "PUT", body, contentType, headers, timeoutMs);
}

HttpClientResponse CurlTransport::patch(const std::string& url,
                                        const std::string& body,
                                        const std::string& contentType,
                                        const std::map<std::string, std::string>& headers,
                                        const std::chrono::milliseconds timeoutMs) noexcept
{
  return perform(url, "PATCH", body, contentType, headers, timeoutMs);
}

HttpClientResponse CurlTransport::post(const std::string& url,
                                       const std::string& body,
                                       const std::string& contentType,
                                       const std::map<std::string, std::string>& headers,
                                       const std::chrono::milliseconds timeoutMs) noexcept
{
  return perform(url, "POST", body, contentType, headers, timeoutMs);
}

std::size_t CurlTransport::writeCallback(char* ptr, std::size_t size, std::size_t nmemb, std::string* buf) noexcept
{
  buf->append(ptr, size * nmemb);
  return size * nmemb;
}

HttpClientResponse CurlTransport::perform(const std::string& url,
                                          const std::string& method,
                                          const std::string& body,
                                          const std::string& contentType,
                                          const std::map<std::string, std::string>& headers,
                                          const std::chrono::milliseconds timeoutMs) noexcept
{
  CURL* curl = curl_easy_init();
  if (!curl)
  {
    return {0, {}, "curl_easy_init() failed"};
  }

  std::string respBody;
  long statusCode = 0; // curl_easy_getinfo(CURLINFO_RESPONSE_CODE) writes a long

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &CurlTransport::writeCallback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respBody);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeoutMs.count()));

  curl_slist* slist = nullptr;
  for (const auto& [k, v] : headers)
  {
    slist = curl_slist_append(slist, (k + ": " + v).c_str());
  }
  if (!contentType.empty())
  {
    slist = curl_slist_append(slist, ("Content-Type: " + contentType).c_str());
  }
  if (slist)
  {
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, slist);
  }

  if (method != "GET")
  {
    // POST sets the body; any other method keeps it and renames the request.
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    if (method != "POST")
    {
      curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
    }
  }

  curl_easy_perform(curl);
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &statusCode);
  if (slist)
  {
    curl_slist_free_all(slist);
  }
  curl_easy_cleanup(curl);

  return {static_cast<std::int32_t>(statusCode), "application/json", respBody};
}

} // namespace boxpp
