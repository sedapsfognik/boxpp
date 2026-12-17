#include "generated/cpp/models/EchoResponseValidator.hpp"
#include "generated/cpp/models/HealthResponseValidator.hpp"
#include "generated/cpp/models/rmq/EchoedValidator.hpp"
#include "service/DemoService.hpp"

#include <string>

#include <spdlog/spdlog.h>

// Health and echo: the same text back over every transport.

boxpp::ServiceResult<HealthResponse> DemoService::health() noexcept
{
  return boxpp::ServiceResult<HealthResponse>::of(HealthResponseValidator::create(std::string{"OK"}));
}

boxpp::ServiceResult<EchoResponse> DemoService::echo(const std::string& text) noexcept
{
  return boxpp::ServiceResult<EchoResponse>::of(EchoResponseValidator::create(text));
}

boxpp::ServiceResult<Echoed> DemoService::echoEvent(const std::string& text) noexcept
{
  return boxpp::ServiceResult<Echoed>::of(EchoedValidator::create(text));
}

boxpp::ServiceResult<void> DemoService::echoed(const Echoed& event) noexcept
{
  spdlog::info("[demo] echoed: '{}'", event.text());
  return boxpp::ServiceResult<void>::of();
}
