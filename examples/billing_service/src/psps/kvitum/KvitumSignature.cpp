#include "psps/kvitum/KvitumSignature.hpp"

#include "generated/cpp/enums/KvitumCurrencyCodeConversions.hpp"
#include "logic/crypto/Hashing.hpp"
#include "psps/transport/FormEncoding.hpp"

#include <algorithm>
#include <array>

#include <boxpp/CheckedAccess.hpp>

namespace billing::psps::kvitum
{

namespace
{

// The fields a callback's signature covers, in std::set's (byte-wise) order, as today's list
// (KvitumPp.cpp:436-440). `sign` and `is_test` are not among them; any other field is ignored.
constexpr std::array<std::string_view, 23> signedFields{
  "callback_rejected_url", "callback_url",  "client_price",  "created",       "customer_id", "description", "failed_url",  "ip_address",
  "is_overwritten",        "lang",          "payer_account", "payment_id",    "payway",      "processed",   "ps_currency", "ps_data",
  "shop_amount",           "shop_currency", "shop_id",       "shop_order_id", "shop_refund", "status",      "success_url",
};

std::string getFieldOrEmpty(const std::map<std::string, std::string>& fields, const std::string& name) noexcept
{
  const std::string* const value = boxpp::valueAt(fields, name);
  return value ? *value : std::string();
}

} // namespace

std::optional<std::string> getPageSignature(
  std::int64_t amount, billing_api::KvitumCurrencyCode currency, std::uint16_t shopId, std::string_view orderId, std::string_view secretKey) noexcept
{
  const std::string text = std::to_string(amount) + ":" + std::to_string(billing_api::toInt(currency)) + ":" + std::to_string(shopId) + ":" +
                           std::string(orderId) + std::string(secretKey);

  return crypto::sha256Hex(text);
}

std::optional<std::string> getCallbackSignature(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept
{
  std::string joined;
  for (const std::string_view name : signedFields)
  {
    const std::string fieldOrEmpty = getFieldOrEmpty(fields, std::string(name));
    if (fieldOrEmpty.empty() || fieldOrEmpty == "null")
    {
      continue;
    }

    if (!joined.empty())
    {
      joined.push_back(':');
    }

    joined += fieldOrEmpty;
  }

  if (joined.empty())
  {
    return std::nullopt;
  }

  std::string decoded = percentDecode(joined, false);
  std::replace(decoded.begin(), decoded.end(), '+', ' ');
  return crypto::sha256Hex(decoded + std::string(secretKey));
}

bool callbackSigned(const std::map<std::string, std::string>& fields, std::string_view secretKey, bool allowTestMode) noexcept
{
  const std::string fieldOrEmpty = getFieldOrEmpty(fields, "sign");
  if (fieldOrEmpty.empty() || fields.empty())
  {
    return false;
  }

  const bool isTest = getFieldOrEmpty(fields, "is_test") == "true";
  if (isTest && !allowTestMode)
  {
    return false;
  }

  const std::optional<std::string> callbackSignature = getCallbackSignature(fields, secretKey);
  return callbackSignature && crypto::sameSignature(fieldOrEmpty, *callbackSignature);
}

} // namespace billing::psps::kvitum
