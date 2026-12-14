#include "billing/providers/interkassa/InterkassaSignature.hpp"

#include "billing/crypto/Hashing.hpp"
#include "billing/transport/FormEncoding.hpp"

#include <algorithm>
#include <array>

#include <boxpp/CheckedAccess.hpp>

namespace billing::providers::interkassa
{

namespace
{

// The fields Interkassa sends with '+' for ' ', which the whole-body decode leaves as they are
// (InterkassaP2PPp.cpp:1117-1134).
constexpr std::array<std::string_view, 8> plusIsSpaceFields{
  "ik_desc",
  "ik_inv_crt",
  "ik_inv_prc",
  "ik_customer_address",
  "ik_customer_city",
  "ik_customer_country",
  "ik_customer_first_name",
  "ik_customer_last_name",
};

std::string withSpaces(std::string_view key, const std::string& value) noexcept
{
  if (std::find(plusIsSpaceFields.begin(), plusIsSpaceFields.end(), key) == plusIsSpaceFields.end())
  {
    return value;
  }
  std::string spaced = value;
  std::replace(spaced.begin(), spaced.end(), '+', ' ');
  return spaced;
}

} // namespace

std::optional<std::string> interkassaSignature(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept
{
  std::string signedText;
  for (const auto& [key, value] : fields)
  {
    if (boxpp::slice(key, 0, 3) == "ik_")
    {
      signedText += value + ":";
    }
  }
  signedText += secretKey;
  return crypto::md5Base64(signedText);
}

bool interkassaWebhookSigned(const std::map<std::string, std::string>& fields, std::string_view secretKey) noexcept
{
  const auto received = fields.find("ik_sign");
  if (received == fields.end())
  {
    return false;
  }
  std::string signedText;
  for (const auto& [key, value] : fields)
  {
    if (key == "ik_sign" || key == "is_test")
    {
      continue;
    }
    signedText += withSpaces(key, value) + ":";
  }
  signedText += secretKey;
  const std::optional<std::string> expected = crypto::md5Base64(signedText);
  // TODO(billing): today's comparison is `==`, not constant-time (bug B29); the answer is the same.
  return expected.has_value() && crypto::sameSignature(billing::percentDecode(received->second, false), *expected);
}

} // namespace billing::providers::interkassa
