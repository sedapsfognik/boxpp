#include "generated/cpp/models/EchoResponseValidator.hpp"
#include "service/DemoService.hpp"

#include <string>

boxpp::ServiceResult<EchoResponse> DemoService::echo(const std::string& text) noexcept
{
  return boxpp::ServiceResult<EchoResponse>::of(EchoResponseValidator::create(text));
}
