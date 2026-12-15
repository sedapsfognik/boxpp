#include "tests/CapturingOutboxWriter.hpp"

std::optional<boxpp::Failure> CapturingOutboxWriter::writeCall(const boxpp::NewOutboxCallData& call) noexcept
{
  calls.push_back(call);
  return std::nullopt;
}
