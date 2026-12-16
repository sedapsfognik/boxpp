#pragma once

#include "generated/cpp/boxpp/NewOutboxCallData.hpp"
#include "generated/cpp/boxpp/ServiceError.hpp"

#include <optional>

namespace boxpp
{

/// Where an at-least-once call is written (docs/proposals/OUTBOX.md): boxpp::SqlTransaction, so the call
/// commits or rolls back with the business rows. The at-least-once forms (a generated
/// <Service><Server>AtLeastOnce, boxpp::RmqAtLeastOnce) write through it; a test gives them a fake.
class OutboxWriter
{
public:
  virtual ~OutboxWriter() noexcept = default;

  /// Writes the call; why it couldn't, otherwise.
  virtual std::optional<ServiceError> writeCall(const NewOutboxCallData& call) noexcept = 0;
};

} // namespace boxpp
