#include "support/TestOptions.hpp"

#include "LedgerOptionsValidator.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "support/TestValues.hpp"

namespace ledger::test
{

LedgerOptions testOptions(const std::uint32_t maxRetries) noexcept
{
  return make<LedgerOptionsValidator>({
    .service     = strong<ServiceName>("test"),
    .max_retries = maxRetries,
  });
}

} // namespace ledger::test
