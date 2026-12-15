#include "DemoService.hpp"
#include "generated/cpp/models/EchoResponseValidator.hpp"
#include "generated/cpp/models/HealthResponseValidator.hpp"
#include "generated/cpp/models/rmq/EchoedValidator.hpp"

#include <string>

#include <spdlog/spdlog.h>

// Health and echo: the same text back over every transport.

boxpp::Outcome<HealthResponse> DemoService::health() noexcept
{
  return boxpp::Outcome<HealthResponse>::of(HealthResponseValidator::create(std::string{"OK"}));
}

boxpp::Outcome<EchoResponse> DemoService::echo(const std::string& text) noexcept
{
  return boxpp::Outcome<EchoResponse>::of(EchoResponseValidator::create(text));
}

boxpp::Outcome<Echoed> DemoService::echoEvent(const std::string& text) noexcept
{
  return boxpp::Outcome<Echoed>::of(EchoedValidator::create(text));
}

boxpp::Outcome<void> DemoService::echoed(const Echoed& event) noexcept
{
  spdlog::info("[demo] echoed: '{}'", event.text());
  return boxpp::Outcome<void>::of();
}
