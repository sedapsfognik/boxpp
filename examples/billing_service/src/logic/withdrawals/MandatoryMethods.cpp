#include "logic/withdrawals/MandatoryMethods.hpp"

#include "generated/cpp/models/FundsOrZeroValidator.hpp"
#include "generated/cpp/models/WithdrawalMethodValidator.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <nlohmann/json.hpp>

namespace billing::withdrawals
{

namespace
{

std::optional<FundsOrZero> getFundsOrZero(billing_api::MoneyType moneyType, billing_api::Currency currency, std::int64_t amount) noexcept
{
  const std::optional<billing_api::CentsOrZero> cents = billing_api::CentsOrZero::create(amount).value;
  if (!cents)
  {
    return std::nullopt;
  }

  const boxpp::CreateResult<FundsOrZero> funds = FundsOrZeroValidator::create({
    .money_type_id = moneyType,
    .currency_id   = currency,
    .amount        = *cents,
  });

  return funds.model ? std::optional<FundsOrZero>(*funds.model) : std::nullopt;
}

std::optional<WithdrawalMethod> withAccount(const WithdrawalMethod& method, const std::string& account) noexcept
{
  WithdrawalMethod::Fields fields                  = method.fields();
  fields.account                                   = account;
  const boxpp::CreateResult<WithdrawalMethod> made = WithdrawalMethodValidator::create(fields);
  return made.model ? std::optional<WithdrawalMethod>(*made.model) : std::nullopt;
}

boxpp::ServiceError noAccount(const WithdrawalMethod& method) noexcept
{
  // TODO(billing): a payment method whose data isn't JSON with an `account` (Internal's '' rows, every
  // method since M/V1.351) makes the legacy request and the hints fail for its player (bug B17); kept,
  // as a failure instead of today's 500. Today: WithdrawalAPI.cpp:505-506, 2711-2712, 2737-2738.
  return internal("player_payment_method " + std::to_string(method.player_payment_method_id().value()) + " has no account in its data");
}

} // namespace

boxpp::ServiceResult<std::vector<WithdrawalMethod>> getMandatoryMethods(const std::vector<PaymentTransactionData>& rows,
                                                                        const std::map<std::int64_t, std::string>& dataByMethod,
                                                                        const MoneyConfig& moneyConfig) noexcept
{
  std::vector<WithdrawalMethod> methods;
  for (const PaymentTransactionData& row : rows)
  {
    if (row.money_type_id() != moneyConfig.money_type_id() || row.currency_id() != moneyConfig.currency_id() || !row.player_payment_method_id())
    {
      continue;
    }

    const std::int64_t methodId = row.player_payment_method_id()->value();
    const std::string* data     = boxpp::valueAt(dataByMethod, methodId);
    if (!data)
    {
      continue; // today's inner join
    }

    if (row.type_id() == billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider)
    {
      const std::optional<FundsOrZero> fundsOrZero = getFundsOrZero(row.money_type_id(), row.currency_id(), row.amount().value());
      if (!fundsOrZero)
      {
        return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(
          internal("deposit row " + std::to_string(row.id().value()) + " has a negative amount"));
      }

      const boxpp::CreateResult<WithdrawalMethod> method = WithdrawalMethodValidator::create({
        .deposit_id               = row.id(),
        .player_payment_method_id = *row.player_payment_method_id(),
        .psp_id                   = row.psp_id(),
        .account                  = *data,
        .funds                    = *fundsOrZero,
      });

      if (!method.model)
      {
        return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(internal("a withdrawal method breaks its model: " + method.error.value_or("")));
      }

      methods.push_back(*method.model);
    }
    else if (row.type_id() == billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider)
    {
      std::int64_t paidOut = row.amount().value();
      while (paidOut != 0)
      {
        const WithdrawalMethod* front = boxpp::firstOf(methods);
        if (!front || front->player_payment_method_id().value() != methodId)
        {
          break;
        }

        const std::int64_t frontAmount = front->funds().amount().value();
        if (frontAmount <= paidOut)
        {
          paidOut -= frontAmount;
          methods.erase(methods.begin());
        }
        else
        {
          const std::optional<WithdrawalMethod> rest = withFunds(*front, frontAmount - paidOut);
          if (!rest)
          {
            break;
          }

          methods.erase(methods.begin());
          methods.insert(methods.begin(), *rest);
          paidOut = 0;
        }
      }
    }
  }

  return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::of(std::move(methods));
}

std::int64_t getRemainingAmount(const std::vector<WithdrawalMethod>& methods, std::int64_t amount) noexcept
{
  std::int64_t total = 0;
  for (const WithdrawalMethod& method : methods)
  {
    total += method.funds().amount().value();
  }

  return amount - total;
}

std::vector<WithdrawalMethod> coverAmount(const std::vector<WithdrawalMethod>& methods, std::int64_t amount) noexcept
{
  std::vector<WithdrawalMethod> kept;
  std::int64_t left = amount;
  for (const WithdrawalMethod& method : methods)
  {
    if (left == 0)
    {
      continue;
    }

    const std::int64_t methodAmount = method.funds().amount().value();
    if (left > methodAmount)
    {
      left -= methodAmount;
      kept.push_back(method);
      continue;
    }

    if (const std::optional<WithdrawalMethod> cut = withFunds(method, left))
    {
      kept.push_back(*cut);
    }

    left = 0;
  }

  return kept;
}

std::optional<WithdrawalMethod> withFunds(const WithdrawalMethod& method, std::int64_t amount) noexcept
{
  const std::optional<FundsOrZero> fundsOrZero = getFundsOrZero(method.funds().money_type_id(), method.funds().currency_id(), amount);
  if (!fundsOrZero)
  {
    return std::nullopt;
  }

  WithdrawalMethod::Fields fields                  = method.fields();
  fields.funds                                     = *fundsOrZero;
  const boxpp::CreateResult<WithdrawalMethod> made = WithdrawalMethodValidator::create(fields);
  return made.model ? std::optional<WithdrawalMethod>(*made.model) : std::nullopt;
}

std::optional<std::string> getAccountOfData(const std::string& data) noexcept
{
  const nlohmann::json parsed = nlohmann::json::parse(data, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_object())
  {
    return std::nullopt;
  }

  const nlohmann::json::const_iterator account = parsed.find("account");
  if (account == parsed.end())
  {
    return std::nullopt;
  }

  if (const std::string* text = account->get_ptr<const std::string*>())
  {
    return *text;
  }

  return std::nullopt;
}

boxpp::ServiceResult<std::vector<WithdrawalMethod>> withParsedAccounts(const std::vector<WithdrawalMethod>& methods) noexcept
{
  std::vector<WithdrawalMethod> parsed;
  for (const WithdrawalMethod& method : methods)
  {
    const std::optional<std::string> accountOfData = getAccountOfData(method.account());
    const std::optional<WithdrawalMethod> named    = accountOfData ? withAccount(method, *accountOfData) : std::nullopt;
    if (!named)
    {
      return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(noAccount(method));
    }

    parsed.push_back(*named);
  }

  return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::of(std::move(parsed));
}

boxpp::ServiceResult<std::vector<WithdrawalMethod>> compressByAccount(const std::vector<WithdrawalMethod>& methods) noexcept
{
  const boxpp::ServiceResult<std::vector<WithdrawalMethod>> named = withParsedAccounts(methods);
  if (!named.ok())
  {
    return named;
  }

  std::vector<WithdrawalMethod> compressed;
  for (const WithdrawalMethod& method : *named.value)
  {
    const WithdrawalMethod* last = boxpp::lastOf(compressed);
    if (last && last->account() == method.account())
    {
      const std::optional<WithdrawalMethod> merged = withFunds(*last, last->funds().amount().value() + method.funds().amount().value());
      if (!merged)
      {
        return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::ofError(internal("merged withdrawal funds overflow"));
      }

      compressed.pop_back();
      compressed.push_back(*merged);
      continue;
    }

    compressed.push_back(method);
  }

  return boxpp::ServiceResult<std::vector<WithdrawalMethod>>::of(std::move(compressed));
}

} // namespace billing::withdrawals
