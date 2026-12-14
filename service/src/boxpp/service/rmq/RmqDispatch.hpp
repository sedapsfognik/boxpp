#pragma once

// How a RabbitMQ queue picks the handler of a message. Free of I/O, so it is tested on its own
// (core/tests/service/RmqDispatchTest.cpp).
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

#include <string>

#include <boxpp/service/rmq/RmqDiscriminator.hpp>

namespace boxpp
{

/// The value of `field` in the JSON object `body`, or why it has none.
RmqDiscriminator rmqDiscriminator(const std::string& body, const std::string& field) noexcept;

} // namespace boxpp
