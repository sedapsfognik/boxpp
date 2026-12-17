// The generated C++ clients (generated/cpp/client/DemoService<Server>Client.hpp) against a
// recording transport (tests/RecordingTransport.hpp): it must compile, and each method must send
// the request the service's spec describes, its credential where the endpoint's `auth:` says (a header,
// a query parameter, authorization: Bearer with the key or a JWT). A method takes the request models'
// Fields and builds the models itself, so a value their validator refuses is the call's error and nothing
// is sent. At least once (docs/proposals/OUTBOX.md), the same call is written instead of sent
// (DemoServiceAdminAtLeastOnce, through an outbox writer that keeps it), without the key, and the sender
// (DemoServiceAdminSender) sends it through the client later, its verdict from the answer.
// Run by the Docker build's tester stage.

#include "generated/cpp/boxpp/OutboxCallDataValidator.hpp"
#include "generated/cpp/client/DemoServiceAdminAtLeastOnce.hpp"
#include "generated/cpp/client/DemoServiceAdminClient.hpp"
#include "generated/cpp/client/DemoServiceAdminSender.hpp"
#include "generated/cpp/client/DemoServicePublicClient.hpp"
#include "generated/cpp/models/requests/CreateNoteRequestValidator.hpp"
#include "generated/cpp/models/requests/NoteRefValidator.hpp"
#include "tests/CapturingOutboxWriter.hpp"
#include "tests/RecordedRequest.hpp"
#include "tests/RecordingTransport.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/service/outbox/Deliveries.hpp>
#include <settings/ClientSettingsValidator.hpp>

namespace
{

std::uint64_t failures = 0;

void expect(const bool ok, const std::string& what) noexcept
{
  std::cout << (ok ? "[ OK ] " : "[FAIL] ") << what << std::endl;
  failures += ok ? 0 : 1;
}

// The request's header `name`, or "" when it has none.
std::string headerOf(const RecordedRequest& request, const std::string& name) noexcept
{
  const std::string* const value = boxpp::valueAt(request.headers, name);
  return value ? *value : std::string();
}

} // namespace

int main()
{
  const auto transport = std::make_shared<RecordingTransport>();
  // A client is built from its settings (where the server is, its key, the timeout), as a service builds the
  // clients of the services it calls from the ClientSettings fields of its settings model.
  const boxpp::CreateResult<ClientSettings> adminSettings = ClientSettingsValidator::create({
    .base_url = "http://localhost:9081",
    .api_key  = "the-key",
    .timeout  = std::chrono::milliseconds{5000},
  });

  expect(adminSettings.ok() && adminSettings.model, "ClientSettings");
  if (!adminSettings.model)
  {
    return 1;
  }

  const demo::DemoServiceAdminClient admin(transport, *adminSettings.model);

  // A derived-type path parameter (public_id: uuid) goes into the path as text.
  const boxpp::CreateResult<NoteRef> ref =
    NoteRefValidator::create<boxpp::NlohmannJsonReader>(std::string(R"({"public_id": "550e8400-e29b-41d4-a716-446655440000"})"));
  expect(ref.ok() && ref.model, "NoteRef from JSON");
  if (!ref.model)
  {
    return 1;
  }

  transport->reply.body = R"({"id": 1, "public_id": "550e8400-e29b-41d4-a716-446655440000", "title": "t", "text": "x", "created_at": 0})";
  admin.httpDemoGetNote(ref.model->fields(), std::string("6f1c2b1a-0000-4000-8000-000000000001"));
  expect(transport->last.method == "GET", "GET note: method");
  expect(transport->last.url == "http://localhost:9081/notes/550e8400-e29b-41d4-a716-446655440000",
         "GET note: uuid path parameter, not in the query string (" + transport->last.url + ")");
  expect(headerOf(transport->last, "x-request-id") == "6f1c2b1a-0000-4000-8000-000000000001", "GET note: header");
  expect(headerOf(transport->last, "x-api-key") == "the-key", "GET note: API key");

  // A JSON body (POST /notes), and the response read back into a Note.
  const boxpp::CreateResult<CreateNoteRequest> draft =
    CreateNoteRequestValidator::create<boxpp::NlohmannJsonReader>(std::string(R"({"text": "a b/c?", "pinned": true})"));
  expect(draft.ok() && draft.model, "CreateNoteRequest from JSON");
  if (!draft.model)
  {
    return 1;
  }

  transport->reply.body = R"({"id": 1, "public_id": "550e8400-e29b-41d4-a716-446655440000", "text": "a b/c?", "pinned": true, "created_at": 1764800000000})";
  const boxpp::ClientResult<Note> stored = admin.httpDemoCreateNote(draft.model->fields());
  expect(transport->last.method == "POST" && transport->last.url == "http://localhost:9081/notes",
         "POST notes: method and URL (" + transport->last.method + " " + transport->last.url + ")");
  expect(transport->last.contentType == "application/json" && transport->last.body.find("a b/c?") != std::string::npos,
         "POST notes: JSON body (" + transport->last.body + ")");
  expect(stored.ok() && stored.data && stored.data->text().value() == "a b/c?", "POST notes: response parsed (" + stored.error.value_or("") + ")");

  // A value the request model refuses (remind_in under a minute) is an error before anything is sent.
  transport->last                         = {};
  const boxpp::ClientResult<Note> refused = admin.httpDemoCreateNote({
    .text      = draft.model->text(),
    .pinned    = false,
    .remind_in = std::chrono::milliseconds{1000},
  });

  expect(!refused.ok() && refused.statusCode == 0 && refused.error.value_or("").rfind("request: ", 0) == 0,
         "a refused request is an error (" + refused.error.value_or("") + ")");
  expect(transport->last.method.empty(), "a refused request is not sent");

  // A non-200 answer is an error result.
  transport->reply                           = {401, "application/json", R"({"error": "no key"})", {}};
  const boxpp::ClientResult<NoteList> denied = admin.httpDemoListNotes();
  expect(!denied.ok() && denied.statusCode == 401, "401 is an error result");

  // The public server's endpoints show the other places of `auth:`. Its client takes a JWT provider too:
  // the server has a `jwt(bearer)` endpoint.
  const boxpp::CreateResult<ClientSettings> publicSettings = ClientSettingsValidator::create({
    .base_url = "http://localhost:9080",
    .api_key  = "the-public-key",
    .timeout  = std::chrono::milliseconds{5000},
  });

  expect(publicSettings.ok() && publicSettings.model, "public ClientSettings");
  if (!publicSettings.model)
  {
    return 1;
  }

  const demo::DemoServicePublicClient publicServer(transport,
                                                   *publicSettings.model,
                                                   []() noexcept
                                                   {
                                                     return std::string("the-token");
                                                   });

  // No `auth:` — no credential anywhere.
  transport->reply = {200, "application/json", R"({"status": "ok"})", {}};
  publicServer.httpDemoHealth();
  expect(transport->last.url == "http://localhost:9080/health" && headerOf(transport->last, "authorization").empty() &&
           headerOf(transport->last, "x-api-key").empty(),
         "health: no credential (" + transport->last.url + ")");

  // auth: key(query access_key) — the key is a query parameter, not a header.
  transport->reply                         = {200, "application/json", R"({"items": []})", {}};
  const boxpp::ClientResult<NoteList> feed = publicServer.httpDemoNotesFeed();
  expect(transport->last.url == "http://localhost:9080/notes/feed?access_key=the-public-key",
         "key(query access_key): the key in the URL (" + transport->last.url + ")");
  expect(headerOf(transport->last, "authorization").empty() && headerOf(transport->last, "x-api-key").empty(), "key(query access_key): no credential header");
  expect(feed.ok(), "key(query access_key): response parsed (" + feed.error.value_or("") + ")");

  // auth: key(bearer) — authorization: Bearer <the key>.
  transport->reply = {200, "application/json", R"({"text": "hi"})", {}};
  publicServer.httpDemoEchoBearer({.text = "hi"});
  expect(headerOf(transport->last, "authorization") == "Bearer the-public-key",
         "key(bearer): authorization: Bearer <key> (" + headerOf(transport->last, "authorization") + ")");
  expect(transport->last.url == "http://localhost:9080/echo/bearer", "key(bearer): no key in the URL");

  // auth: jwt(bearer) — authorization: Bearer <a token of the JWT provider>.
  publicServer.httpDemoEchoJwt({.text = "hi"});
  expect(headerOf(transport->last, "authorization") == "Bearer the-token",
         "jwt(bearer): authorization: Bearer <token> (" + headerOf(transport->last, "authorization") + ")");

  // auth: key(header x-api-key) on the admin server, lowercase like every header name.
  admin.httpDemoListNotes();
  expect(headerOf(transport->last, "x-api-key") == "the-key" && headerOf(transport->last, "authorization").empty(),
         "key(header x-api-key): the key in x-api-key");

  // At least once: the call is written, not sent, with its body and headers and without the key.
  CapturingOutboxWriter outbox;
  transport->last = {};
  const demo::DemoServiceAdminAtLeastOnce atLeastOnce(outbox, std::string("note-7"));
  const std::optional<boxpp::ServiceError> echoWritten = atLeastOnce.httpDemoEcho({.text = "again"}, std::string("6f1c2b1a-0000-4000-8000-000000000002"));
  const std::optional<boxpp::ServiceError> noteWritten = atLeastOnce.httpDemoGetNote(ref.model->fields());
  const boxpp::NewOutboxCallData* const echoCall       = boxpp::elementAt(outbox.calls, 0);
  const boxpp::NewOutboxCallData* const noteCall       = boxpp::elementAt(outbox.calls, 1);
  expect(!echoWritten && !noteWritten && echoCall && noteCall, "at least once: two calls written");
  expect(transport->last.method.empty(), "at least once: nothing sent");
  if (!echoCall || !noteCall)
  {
    return 1;
  }

  expect(echoCall->client() == "DemoService/admin" && echoCall->endpoint() == "httpDemoEcho" &&
           echoCall->ordering_key() == std::optional<std::string>("note-7"),
         "at least once: the call names its client, endpoint and ordering key");
  expect(echoCall->request().find("\"again\"") != std::string::npos && echoCall->request().find("x-request-id") != std::string::npos,
         "at least once: the body and the header are stored (" + echoCall->request() + ")");
  expect(echoCall->request().find("the-key") == std::string::npos, "at least once: no credential is stored");
  const std::optional<boxpp::ServiceError> refusedWrite = atLeastOnce.httpDemoEcho({.text = ""}, std::nullopt);
  expect(refusedWrite.has_value() && outbox.calls.size() == 2, "at least once: a refused request writes nothing");

  // The sender reads a stored call back and sends it through the client, the key where `auth:` says.
  const demo::DemoServiceAdminSender sender(admin);
  const boxpp::CreateResult<boxpp::OutboxCallData> storedCall = boxpp::OutboxCallDataValidator::create({
    .id           = 1,
    .client       = echoCall->client(),
    .endpoint     = echoCall->endpoint(),
    .request      = echoCall->request(),
    .ordering_key = echoCall->ordering_key(),
    .attempts     = 0,
    .last_error   = std::nullopt,
  });

  expect(storedCall.ok() && storedCall.model && sender.client() == "DemoService/admin", "at least once: a stored call");
  if (!storedCall.model)
  {
    return 1;
  }

  transport->reply                = {200, "application/json", R"({"text": "again"})", {}};
  const boxpp::Delivery delivered = sender.send(*storedCall.model);
  expect(delivered.type() == boxpp::DeliveryType::Delivered, "at least once: a 200 is delivered (" + boxpp::deliveryText(delivered) + ")");
  expect(transport->last.method == "POST" && transport->last.url == "http://localhost:9081/echo" && transport->last.body.find("again") != std::string::npos,
         "at least once: sent as the client sends it (" + transport->last.url + ")");
  expect(headerOf(transport->last, "x-api-key") == "the-key" && headerOf(transport->last, "x-request-id") == "6f1c2b1a-0000-4000-8000-000000000002",
         "at least once: the key from the client's settings, the stored header");
  transport->reply = {503, "application/json", R"({"error": "down"})", {}};
  expect(sender.send(*storedCall.model).type() == boxpp::DeliveryType::Retry, "at least once: a 503 is retried");
  transport->reply = {400, "application/json", R"({"error": "bad"})", {}};
  expect(sender.send(*storedCall.model).type() == boxpp::DeliveryType::Refused, "at least once: a 400 is refused");

  std::cout << (failures == 0 ? "client: all checks passed" : "client: checks failed") << std::endl;
  return failures == 0 ? 0 : 1;
}
