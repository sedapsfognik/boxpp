#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/detail/ResultMacroParts.hpp>

namespace boxpp::detail
{

bool gotThrough(const std::optional<ServiceError>& refusal) noexcept
{
  return !refusal.has_value();
}

ServiceError callFailure(const std::optional<ServiceError>& refusal) noexcept
{
  return refusal ? *refusal : internal("a step refused without a reason");
}

bool gotThrough(const ServiceClientVoidResult& result) noexcept
{
  return result.ok();
}

ServiceError callFailure(const ServiceClientVoidResult& result) noexcept
{
  return serviceCallFailure(result.statusCode, result.error);
}

ServiceError serviceCallFailure(const std::int32_t statusCode, const std::optional<std::string>& error) noexcept
{
  const std::string text = error.value_or(statusCode == 0 ? "no answer" : "HTTP " + std::to_string(statusCode));
  return statusCode >= 400 && statusCode < 500 ? internal("another service refused our call: " + text) : badGateway(text);
}

void valueOfCall(ServiceClientVoidResult&& /*result*/) noexcept
{
}

void valueOfCall(StorageResult<void>&& /*result*/) noexcept
{
}

void valueOfCall(ServiceResult<void>&& /*result*/) noexcept
{
}

void valueOfCall(std::optional<ServiceError>&& /*refusal*/) noexcept
{
}

ServiceError noValue(const std::uint16_t status, const std::string& message) noexcept
{
  return statusError(status, message);
}

} // namespace boxpp::detail
