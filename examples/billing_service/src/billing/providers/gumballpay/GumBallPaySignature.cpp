#include "billing/providers/gumballpay/GumBallPaySignature.hpp"

#include "billing/crypto/Hashing.hpp"

namespace billing::providers::gumballpay
{

std::optional<std::string> saleFormControl(
  std::string_view groupId, std::string_view clientOrderId, std::int64_t amountCents, std::string_view email, std::string_view controlKey) noexcept
{
  return crypto::sha1Hex(std::string(groupId) + std::string(clientOrderId) + std::to_string(amountCents) + std::string(email) + std::string(controlKey));
}

std::optional<std::string> orderControl(std::string_view login, std::string_view clientOrderId, std::string_view orderId, std::string_view controlKey) noexcept
{
  return crypto::sha1Hex(std::string(login) + std::string(clientOrderId) + std::string(orderId) + std::string(controlKey));
}

} // namespace billing::providers::gumballpay
