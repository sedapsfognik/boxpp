#include "enums/DeliveryKindConversions.hpp"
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

Delivery deliveryOfKind(const DeliveryKind kind, const std::optional<std::string>& reason) noexcept
{
  const CreateResult<Delivery> made = DeliveryValidator::create(Delivery::Fields{
    .kind   = kind,
    .reason = reason,
  });
  if (!made.model)
  {
    // Delivery's fields have no constraints: every kind and reason is valid.
    fatal("boxpp::Delivery refused: " + made.error.value_or("no model"));
  }

  return *made.model;
}

} // namespace

Delivery delivered() noexcept
{
  return deliveryOfKind(DeliveryKind::Delivered, std::nullopt);
}

Delivery retry(const std::string& reason) noexcept
{
  return deliveryOfKind(DeliveryKind::Retry, reason);
}

Delivery refused(const std::string& reason) noexcept
{
  return deliveryOfKind(DeliveryKind::Refused, reason);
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
  const std::string kind = toStringStd(delivery.kind());
  return delivery.reason() ? kind + ": " + *delivery.reason() : kind;
}

} // namespace boxpp
