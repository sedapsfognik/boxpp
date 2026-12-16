#include "enums/DeliveryTypeConversions.hpp"
#include "generated/cpp/boxpp/DeliveryValidator.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/Fatal.hpp>
#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/outbox/Deliveries.hpp>

namespace boxpp
{

namespace
{

Delivery deliveryOfType(const DeliveryType type, const std::optional<std::string>& reason) noexcept
{
  const CreateResult<Delivery> made = DeliveryValidator::create(Delivery::Fields{
    .type   = type,
    .reason = reason,
  });
  if (!made.model)
  {
    // Delivery's fields have no constraints: every type and reason is valid.
    fatal("boxpp::Delivery refused: " + made.error.value_or("no model"));
  }

  return *made.model;
}

} // namespace

Delivery delivered() noexcept
{
  return deliveryOfType(DeliveryType::Delivered, std::nullopt);
}

Delivery retry(const std::string& reason) noexcept
{
  return deliveryOfType(DeliveryType::Retry, reason);
}

Delivery refused(const std::string& reason) noexcept
{
  return deliveryOfType(DeliveryType::Refused, reason);
}

Delivery deliveryOf(const std::int32_t status, const std::optional<std::string>& error) noexcept
{
  if (status >= 200 && status < 300)
  {
    return delivered();
  }

  const std::string reason = error.value_or("HTTP " + std::to_string(status));
  if (status == 0)
  {
    return retry(error.value_or("no answer"));
  }

  if (status >= 500 || status == 401 || status == 403 || status == 408 || status == 429)
  {
    return retry(reason);
  }

  return refused(reason);
}

std::string deliveryText(const Delivery& delivery) noexcept
{
  const std::string type = toStringStd(delivery.type());
  return delivery.reason() ? type + ": " + *delivery.reason() : type;
}

} // namespace boxpp
