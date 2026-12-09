// Two protocols in one program: the demo's (no PROTOCOL) and the ledger's (PROTOCOL ledger).
// Both define HealthResponse and HealthResponse.proto.
#include "generated/cpp/client/DemoServiceClient.hpp"           // demo: ::HealthResponse, …
#include "generated/cpp/models/HealthResponse.pb.h"
#include "generated/cpp/models/HealthResponseValidator.hpp"
#include "ledger/client/LedgerServiceClient.hpp"                // ledger: ledger_api::HealthResponse, …
#include "ledger/models/Funds.pb.h"
#include "ledger/models/FundsValidator.hpp"
#include "ledger/models/HealthResponse.pb.h"
#include "ledger/models/HealthResponseValidator.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>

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

  const auto funds = ledger_api::FundsValidator::create<Reader>(std::string(R"({"money_type": 1, "currency": 978, "amount": 600})"));
  expect(funds.ok(), "ledger_api::Funds", funds.error);

  // Both HealthResponse.proto in protobuf's descriptor pool, under different names.
  const demo::service::HealthResponse demoMessage;
  const ledger_api::service::HealthResponse ledgerMessage;
  const auto& demoFile   = demoMessage.GetDescriptor()->file()->name();
  const auto& ledgerFile = ledgerMessage.GetDescriptor()->file()->name();
  expect(demoFile != ledgerFile && ledgerFile == "ledger/models/HealthResponse.proto",
         "HealthResponse.proto twice: " + std::string(demoFile) + ", " + std::string(ledgerFile));

  // Both protocols' clients in one translation unit.
  expect(sizeof(demo::DemoServicePublicClient) > 0, "the demo's client");
  expect(sizeof(ledger_api::LedgerServiceAdminClient) > 0, "the ledger's client");

  std::printf("%s\n", failures == 0 ? "ALL OK" : "FAILED");
  return failures == 0 ? 0 : 1;
}
