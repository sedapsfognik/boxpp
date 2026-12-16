#include <cctype>
#include <cstdint>
#include <map>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/client/CurlTransport.hpp>

#include <string_view>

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

std::size_t CurlTransport::writeCallback(char* data, std::size_t size, std::size_t count, void* userdata) noexcept
{
  const std::size_t length = size * count;
  if (!data || !userdata)
  {
    return length;
  }

  std::string& body = *static_cast<std::string*>(userdata); // safe: CURLOPT_WRITEDATA is the response's body
  body.append(data, length);                                // safe: curl hands `length` bytes
  return length;
}

HttpClientResponse CurlTransport::perform(const std::string& url,
                                          const std::string& method,
                                          const std::string& body,
                                          const std::string& contentType,
                                          const std::map<std::string, std::string>& headers,
                                          const std::chrono::milliseconds timeoutMs) noexcept
{
  CurlHandle handle = takeHandle();
  CURL* const curl  = handle.get();
  if (!curl)
  {
    return {0, {}, "curl_easy_init() failed", {}};
  }

  std::string respBody;
  std::map<std::string, std::string> respHeaders;
  long statusCode = 0; // curl_easy_getinfo(CURLINFO_RESPONSE_CODE) writes a long

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &CurlTransport::writeCallback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respBody);
  curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, &CurlTransport::headerCallback);
  curl_easy_setopt(curl, CURLOPT_HEADERDATA, &respHeaders);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeoutMs.count()));

  curl_slist* slist = nullptr;
  for (const auto& [k, v] : headers)
  {
    slist = curl_slist_append(slist, (k + ": " + v).c_str());
  }

  if (!contentType.empty())
  {
    slist = curl_slist_append(slist, ("content-type: " + contentType).c_str());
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
  // The handle goes back with its connection; its options (which point at this call's headers,
  // body and response) are cleared first.
  giveBack(std::move(handle));
  if (slist)
  {
    curl_slist_free_all(slist);
  }

  return {static_cast<std::int32_t>(statusCode), "application/json", respBody, respHeaders};
}

std::size_t CurlTransport::headerCallback(char* data, std::size_t size, std::size_t count, void* userdata) noexcept
{
  const std::size_t length = size * count;
  if (!data || !userdata)
  {
    return length;
  }

  // safe: CURLOPT_HEADERDATA is the response's header map; curl hands `length` bytes
  addHeaderLine(std::string_view(data, length), *static_cast<std::map<std::string, std::string>*>(userdata));
  return length;
}

void CurlTransport::addHeaderLine(const std::string_view line, std::map<std::string, std::string>& headers) noexcept
{
  const std::size_t colon = line.find(':');
  if (colon == std::string_view::npos)
  {
    return; // the status line, or the blank line that ends the headers
  }

  std::string name(boxpp::slice(line, 0, colon));
  for (char& character : name)
  {
    character = static_cast<char>(std::tolower(static_cast<std::uint8_t>(character)));
  }

  const std::string_view rest = boxpp::slice(line, colon + 1);
  const std::size_t first     = rest.find_first_not_of(" \t");
  const std::size_t last      = rest.find_last_not_of(" \t\r\n");
  const std::string value     = first == std::string_view::npos ? std::string() : std::string(boxpp::slice(rest, first, last - first + 1));
  headers.insert_or_assign(std::move(name), value);
}

CurlTransport::CurlHandle CurlTransport::takeHandle() noexcept
{
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (!idle_.empty())
    {
      CurlHandle handle = std::move(idle_.at(idle_.size() - 1)); // not empty: the index is there
      idle_.pop_back();
      return handle;
    }
  }

  return CurlHandle(curl_easy_init(), &curl_easy_cleanup);
}

void CurlTransport::giveBack(CurlHandle handle) noexcept
{
  if (!handle)
  {
    return;
  }

  curl_easy_reset(handle.get()); // keeps live connections and the DNS cache
  const std::lock_guard<std::mutex> lock(mutex_);
  idle_.push_back(std::move(handle));
}

} // namespace boxpp
