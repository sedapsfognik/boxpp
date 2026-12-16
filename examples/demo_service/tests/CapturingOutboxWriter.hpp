#pragma once

#include "generated/cpp/boxpp/NewOutboxCallData.hpp"

#include <optional>
#include <vector>

#include <boxpp/service/outbox/OutboxWriter.hpp>

/// An outbox writer that writes nothing: it keeps the at-least-once calls it was given, in order, as a
/// storage transaction would write them in boxpp_outbox.
class CapturingOutboxWriter : public boxpp::OutboxWriter
{
public:
  std::optional<boxpp::ServiceError> writeCall(const boxpp::NewOutboxCallData& call) noexcept override;

  std::vector<boxpp::NewOutboxCallData> calls = {};
};
