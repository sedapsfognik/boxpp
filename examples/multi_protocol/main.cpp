// Two protocols in one program: the demo's (no PROTOCOL) and the ledger's (PROTOCOL ledger).
// Both define HealthResponse. (Neither has a protobuf endpoint, so with PROTOBUF AUTO neither
// compiles .proto files: there is no descriptor pool to share.)
#include "generated/cpp/client/DemoServicePublicClient.hpp"     // demo: ::HealthResponse, …
#include "generated/cpp/models/HealthResponseValidator.hpp"
#include "ledger/client/LedgerServiceAdminClient.hpp"           // ledger: ledger_api::HealthResponse, …
#include "ledger/models/FundsValidator.hpp"
#include "ledger/models/HealthResponseValidator.hpp"

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>

#include <cstdio>
#include <optional>
#include <string>

namespace
{
int failures = 0;

void expect(bool ok, const std::string& what, const std::optional<std::string>& error = std::nullopt)
{
  std::printf("%s %s%s%s\n", ok ? "ok  " : "FAIL", what.c_str(), error ? ": " : "", error ? error->c_str() : "");
  failures += ok ? 0 : 1;
}
} // namespace

int main()
{
  using Reader = boxpp::NlohmannJsonReader;

  const auto demoHealth   = HealthResponseValidator::create<Reader>(std::string(R"({"status": "ok"})"));
  const auto ledgerHealth = ledger_api::HealthResponseValidator::create<Reader>(std::string(R"({"status": "ok"})"));
  expect(demoHealth.ok(), "::HealthResponse (demo)", demoHealth.error);
  expect(ledgerHealth.ok(), "ledger_api::HealthResponse (ledger)", ledgerHealth.error);

  const auto funds =
    ledger_api::FundsValidator::create<Reader>(std::string(R"({"money_type_id": 1, "currency_id": 978, "amount": 600})"));
  expect(funds.ok(), "ledger_api::Funds", funds.error);

  // Both protocols' clients in one translation unit.
  expect(sizeof(demo::DemoServicePublicClient) > 0, "the demo's client");
  expect(sizeof(ledger_api::LedgerServiceAdminClient) > 0, "the ledger's client");

  std::printf("%s\n", failures == 0 ? "ALL OK" : "FAILED");
  return failures == 0 ? 0 : 1;
}
