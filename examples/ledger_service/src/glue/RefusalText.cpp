#include "src/glue/RefusalText.hpp"

namespace ledger_service
{

std::string refusalText(const PostingOutcome& outcome) noexcept
{
  return outcome.error() ? outcome.error()->value() : std::string();
}

} // namespace ledger_service
