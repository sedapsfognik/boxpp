#pragma once

// How a RabbitMQ queue picks the handler of a message. Header-only and free of
// I/O, so it is tested on its own (core/tests/service/test_rmq_dispatch.cpp).
//
// A queue (rmq/<connection>/<queue> in the spec) takes either one message, or
// the messages of one family: a base model with a `unique: override` field
// that each message fixes with `const:`. The body is the message's JSON, the
// field included; its value selects the handler:
//
//   {"type_id": 2, "note": {...}}      → field type_id, value 2      → StoreNote
//   {"event": "note_stored", ...}      → field event, value "note_stored" → NoteStored
//
// Values are compared as JSON text ("2", "\"note_stored\""), so an integer and
// a string family work the same way.

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace boxpp
{

/// A queue the service consumes: where it is declared, how it is bound, and
/// which body field tells its messages apart (empty: it takes one message).
struct RmqQueueDef
{
  std::string                                      connection; ///< resources.rabbitmq name
  std::string                                      queue;
  std::string                                      field;    ///< the family's field; empty for a one-message queue
  std::vector<std::pair<std::string, std::string>> bindings; ///< (exchange, routing key — wildcards allowed)
};

/// The value of a body's family field, as JSON text — or why there is none.
struct RmqDiscriminator
{
  std::optional<std::string> value; ///< "2" / "\"note_stored\""
  std::string                error;
};

inline RmqDiscriminator rmqDiscriminator(const std::string& body, const std::string& field)
{
  const auto json = nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false);
  if (json.is_discarded() || !json.is_object())
  {
    return { std::nullopt, "the body is not a JSON object" };
  }
  const auto it = json.find(field);
  if (it == json.end())
  {
    return { std::nullopt, "'" + field + "' is missing — it tells the queue's messages apart" };
  }
  if (!it->is_number_integer() && !it->is_string())
  {
    return { std::nullopt, "'" + field + "' must be an integer or a string" };
  }
  return { it->dump(), {} };
}

} // namespace boxpp
