#include "psps/fourbill/FourBillRequests.hpp"

#include "generated/cpp/models/psps/FourBillPayeeNameValidator.hpp"
#include "generated/cpp/models/psps/FourBillPayoutFieldsValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <algorithm>
#include <cstdint>

#include <boxpp/CheckedAccess.hpp>

namespace billing::psps::fourbill
{

namespace
{

std::optional<std::string> getGivenOrNone(const std::string& text) noexcept
{
  return text.empty() ? std::optional<std::string>() : std::optional<std::string>(text);
}

} // namespace

std::string withUuid(std::string_view urlFormat, std::string_view transactionUuid) noexcept
{
  static constexpr std::string_view placeholder = "%1%";
  const std::uint64_t at                        = urlFormat.find(placeholder);
  if (at == std::string_view::npos)
  {
    return std::string(urlFormat);
  }

  return std::string(boxpp::slice(urlFormat, 0, at)) + std::string(transactionUuid) + std::string(boxpp::slice(urlFormat, at + placeholder.size()));
}

std::string getLocaleFor(const std::optional<billing_api::LanguageCode>& language, const std::vector<billing_api::LanguageCode>& available) noexcept
{
  if (language && std::find(available.begin(), available.end(), *language) != available.end())
  {
    return std::string(language->value());
  }

  return "en";
}

std::optional<FourBillPayeeName> getPayeeName(std::string_view cardHolderName) noexcept
{
  const std::uint64_t space = cardHolderName.find(' ');
  if (space == std::string_view::npos)
  {
    return std::nullopt;
  }

  return expectValid(FourBillPayeeNameValidator::create({
                       .first_name = std::string(boxpp::slice(cardHolderName, 0, space)),
                       .last_name  = std::string(boxpp::slice(cardHolderName, space + 1)),
                     }),
                     "FourBillPayeeName");
}

boxpp::ServiceResult<FourBillPayoutFields> getPayoutFields(const std::string& pix,
                                                           const std::string& documentId,
                                                           const std::string& email,
                                                           const std::string& phone,
                                                           const std::string& cbuCvu,
                                                           const std::string& cardHolderName) noexcept
{
  const bool isPix                            = !pix.empty();
  const std::optional<FourBillPayeeName> name = cardHolderName.empty() ? std::optional<FourBillPayeeName>() : getPayeeName(cardHolderName);
  if (!cardHolderName.empty() && !name)
  {
    return boxpp::ServiceResult<FourBillPayoutFields>::ofError(
      badRequest(billing_api::DepositErrorCode::DepositInsufficientData, "Invalid full name provided"));
  }

  // Today's "TODO: make better": the e-mail only for a payout without a pix key.
  return boxpp::ServiceResult<FourBillPayoutFields>::of(expectValid(FourBillPayoutFieldsValidator::create({
                                                                      .pix_key        = isPix ? getGivenOrNone(pix) : std::nullopt,
                                                                      .tax_id         = isPix ? pix : documentId,
                                                                      .tax_id_country = isPix ? std::optional<std::string>("BRA") : std::nullopt,
                                                                      .email          = isPix ? std::nullopt : getGivenOrNone(email),
                                                                      .phone          = getGivenOrNone(phone),
                                                                      .cbuCvu         = getGivenOrNone(cbuCvu),
                                                                      .first_name     = name ? std::optional<std::string>(name->first_name()) : std::nullopt,
                                                                      .last_name      = name ? std::optional<std::string>(name->last_name()) : std::nullopt,
                                                                    }),
                                                                    "FourBillPayoutFields"));
}

} // namespace billing::psps::fourbill
