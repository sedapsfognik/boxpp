#include "tests/CapturingOutboxWriter.hpp"

std::optional<boxpp::ServiceError> CapturingOutboxWriter::writeCall(const boxpp::NewOutboxCallData& call) noexcept
{
  calls.push_back(call);
  return std::nullopt;
}
