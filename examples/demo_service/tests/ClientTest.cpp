// The generated C++ client (generated/cpp/client/DemoServiceClient.hpp) against a
// recording transport: it must compile, and each method must send the request
// the service's spec describes. Run by the Docker build's tester stage.

#include "generated/cpp/client/DemoServiceClient.hpp"

#include <iostream>
#include <map>
#include <memory>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>

namespace
{

struct Request
{
  std::string method, url, body, contentType;
  std::map<std::string, std::string> headers;
};

// Remembers the last request and answers with a fixed response.
class RecordingTransport : public boxpp::IHttpTransport
{
public:
  Request last;
  boxpp::HttpClientResponse reply{200, "application/json", "{}"};

  boxpp::HttpClientResponse get(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds) noexcept override
  {
    return record("GET", url, {}, {}, headers);
  }

  boxpp::HttpClientResponse remove(const std::string& url, const std::map<std::string, std::string>& headers, std::chrono::milliseconds) noexcept override
  {
    return record("DELETE", url, {}, {}, headers);
  }

  boxpp::HttpClientResponse post(const std::string& url,
                                 const std::string& body,
                                 const std::string& contentType,
                                 const std::map<std::string, std::string>& headers,
                                 std::chrono::milliseconds) noexcept override
  {
    return record("POST", url, body, contentType, headers);
  }

  boxpp::HttpClientResponse put(const std::string& url,
                                const std::string& body,
                                const std::string& contentType,
                                const std::map<std::string, std::string>& headers,
                                std::chrono::milliseconds) noexcept override
  {
    return record("PUT", url, body, contentType, headers);
  }

  boxpp::HttpClientResponse patch(const std::string& url,
                                  const std::string& body,
                                  const std::string& contentType,
                                  const std::map<std::string, std::string>& headers,
                                  std::chrono::milliseconds) noexcept override
  {
    return record("PATCH", url, body, contentType, headers);
  }

private:
  boxpp::HttpClientResponse record(std::string method,
                                   const std::string& url,
                                   const std::string& body,
                                   const std::string& contentType,
                                   const std::map<std::string, std::string>& headers) noexcept
  {
    last = {std::move(method), url, body, contentType, headers};
    return reply;
  }
};

int failures = 0;

void expect(bool ok, const std::string& what) noexcept
{
  std::cout << (ok ? "[ OK ] " : "[FAIL] ") << what << std::endl;
  failures += ok ? 0 : 1;
}

} // namespace

int main()
{
  auto transport = std::make_shared<RecordingTransport>();
  demo::DemoServiceAdminClient admin(transport, {}, "the-key", "http://localhost:9081");

  // A derived-type path parameter (public_id: uuid) goes into the path as text.
  auto ref = NoteRefValidator::create<boxpp::NlohmannJsonReader>(std::string(R"({"public_id": "550e8400-e29b-41d4-a716-446655440000"})"));
  expect(ref.ok() && ref.model, "NoteRef from JSON");
  if (!ref.model)
  {
    return 1;
  }
  transport->reply.body = R"({"id": 1, "public_id": "550e8400-e29b-41d4-a716-446655440000", "title": "t", "text": "x", "created_at": 0})";
  admin.httpDemoGetNote(*ref.model, std::string("6f1c2b1a-0000-4000-8000-000000000001"));
  expect(transport->last.method == "GET", "GET note: method");
  expect(transport->last.url == "http://localhost:9081/notes/550e8400-e29b-41d4-a716-446655440000",
         "GET note: uuid path parameter, not in the query string (" + transport->last.url + ")");
  const auto header = [&transport](const std::string& name)
  {
    const auto* const value = boxpp::valueAt(transport->last.headers, name);
    return value ? *value : std::string();
  };
  expect(header("X-Request-Id") == "6f1c2b1a-0000-4000-8000-000000000001", "GET note: header");
  expect(header("X-Api-Key") == "the-key", "GET note: API key");

  // A JSON body (POST /notes), and the response read back into a Note.
  auto draft = CreateNoteRequestValidator::create<boxpp::NlohmannJsonReader>(std::string(R"({"text": "a b/c?", "pinned": true})"));
  expect(draft.ok() && draft.model, "CreateNoteRequest from JSON");
  if (!draft.model)
  {
    return 1;
  }
  transport->reply.body = R"({"id": 1, "public_id": "550e8400-e29b-41d4-a716-446655440000", "text": "a b/c?", "pinned": true, "created_at": 1764800000000})";
  auto stored           = admin.httpDemoCreateNote(*draft.model);
  expect(transport->last.method == "POST" && transport->last.url == "http://localhost:9081/notes",
         "POST notes: method and URL (" + transport->last.method + " " + transport->last.url + ")");
  expect(transport->last.contentType == "application/json" && transport->last.body.find("a b/c?") != std::string::npos,
         "POST notes: JSON body (" + transport->last.body + ")");
  expect(stored.ok() && stored.data && stored.data->text().value() == "a b/c?", "POST notes: response parsed (" + stored.error.value_or("") + ")");

  // A non-200 answer is an error result.
  transport->reply = {401, "application/json", R"({"error": "no key"})"};
  auto denied      = admin.httpDemoListNotes();
  expect(!denied.ok() && denied.statusCode == 401, "401 is an error result");

  std::cout << (failures == 0 ? "client: all checks passed" : "client: checks failed") << std::endl;
  return failures == 0 ? 0 : 1;
}
