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

bool gotThrough(const ClientVoidResult& result) noexcept
{
  return result.ok();
}

ServiceError callFailure(const ClientVoidResult& result) noexcept
{
  return badGateway(result.error.value_or("no answer"));
}

void valueOfCall(ClientVoidResult&& /*result*/) noexcept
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
