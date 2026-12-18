#include "psps/unityfinance/UnityFinanceSignature.hpp"

#include "logic/crypto/Hashing.hpp"
#include "psps/transport/FormEncoding.hpp"

#include <algorithm>
#include <array>

#include <boxpp/CheckedAccess.hpp>

namespace billing::psps::unityfinance
{

namespace
{

// The fields UnityFinance sends with '+' for ' ', which the whole-body decode leaves as they are
// (UnityFinancePp.cpp:564-573).
constexpr std::array<std::string_view, 10> plusIsSpaceFields{
  "ik_desc",
  "ik_error_desc",
  "ik_inv_crt",
  "ik_inv_prc",
  "ik_customer_address",
  "ik_customer_city",
  "ik_customer_country",
  "ik_customer_first_name",
  "ik_customer_last_name",
  "ik_customer_email",
};

std::map<std::string, std::string> withSpaces(const std::map<std::string, std::string>& fields) noexcept
{
  std::map<std::string, std::string> spaced;
  for (const auto& [key, value] : fields)
  {
    std::string field = value;
    if (std::find(plusIsSpaceFields.begin(), plusIsSpaceFields.end(), key) != plusIsSpaceFields.end())
    {
      std::replace(field.begin(), field.end(), '+', ' ');
    }

    spaced.insert_or_assign(key, field);
  }

  return spaced;
}

} // namespace

std::optional<std::string> getUnityFinanceSignature(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept
{
  std::string signedText;
  for (const auto& [key, value] : fields)
  {
    if (key != "is_test" && key != "ik_sign" && boxpp::slice(key, 0, 3) == "ik_")
    {
      signedText += value + ":";
    }
  }

  signedText += secretKey;
  return crypto::sha256Base64(signedText);
}

bool unityFinanceWebhookSigned(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept
{
  const auto received = fields.find("ik_sign");
  if (received == fields.end())
  {
    return false;
  }

  const std::optional<std::string> unityFinanceSignature = getUnityFinanceSignature(withSpaces(fields), secretKey);
  // TODO(billing): today's comparison is `==`, not constant-time (bug 9); the answer is the same.
  return unityFinanceSignature.has_value() && crypto::sameSignature(billing::percentDecode(received->second, false), *unityFinanceSignature);
}

} // namespace billing::psps::unityfinance
