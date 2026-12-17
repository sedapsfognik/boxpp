#include "generated/cpp/models/rmq/EchoedValidator.hpp"
#include "service/DemoService.hpp"

#include <string>

boxpp::ServiceResult<Echoed> DemoService::echoEvent(const std::string& text) noexcept
{
  return boxpp::ServiceResult<Echoed>::of(EchoedValidator::create(text));
}
