#pragma once

// boxpp's `uuid` type (spec/types/uuid.yaml).
//
// The class, boxpp::Uuid, is generated from the spec when boxpp core is built:
// Uuid::create(text) validates the 8-4-4-4-12 form (any letter case) and keeps
// the text as given, value() returns it. Like every strong type it converts to
// or from nothing else.

#include <boxpp/types/generated/uuid.hpp>

namespace boxpp
{

/// A new random UUID (version 4, RFC 9562), in lower case.
Uuid generateUuid() noexcept;

} // namespace boxpp
