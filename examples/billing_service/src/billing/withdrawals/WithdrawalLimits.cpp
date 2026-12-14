#include "billing/withdrawals/WithdrawalLimits.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "billing/storage/ProviderCatalog.hpp"
#include "billing/withdrawals/LimitRules.hpp"
#include "billing/withdrawals/RequisiteMasks.hpp"
#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/account/LimitCheckRequestValidator.hpp"
#include "generated/cpp/models/withdrawals/GlobalWindowUsageValidator.hpp"

#include <chrono>
#include <set>
#include <utility>

#include <boost/regex.hpp>
#include <boxpp/CheckedAccess.hpp>

namespace billing::withdrawals
{

namespace
{

Outcome<std::optional<WithdrawalLimitVerdict>> noVerdict() noexcept
{
  return Outcome<std::optional<WithdrawalLimitVerdict>>::of(std::nullopt);
}

Outcome<std::optional<WithdrawalLimitVerdict>> verdictOf(billing_api::LimitCheckResult result, billing_api::WithdrawalErrorCode code) noexcept
{
  return Outcome<std::optional<WithdrawalLimitVerdict>>::of(limitVerdict(result, 0, 0, code));
}

// The rows of `types` of a money config (newest first), all time.
Outcome<std::vector<PaymentTransactionData>> rowsOf(BillingTx& tx,
                                                    const billing_api::PlayerId& player,
                                                    billing_api::TransactionType type,
                                                    billing_api::MoneyType moneyType,
                                                    billing_api::Currency currency,
                                                    std::optional<std::chrono::system_clock::time_point> since) noexcept
{
  const Outcome<std::vector<PaymentTransactionData>> rows = storage::playerRows(tx, player, {type}, since);
  if (!rows.ok())
  {
    return rows;
  }
  std::vector<PaymentTransactionData> kept;
  for (const PaymentTransactionData& row : *rows.value)
  {
    if (row.money_type_id() == moneyType && row.currency_id() == currency)
    {
      kept.push_back(row);
    }
  }
  return Outcome<std::vector<PaymentTransactionData>>::of(std::move(kept));
}

// Today's Ludoman check through account_service (BalanceController.cpp:3142-3178).
Outcome<std::optional<WithdrawalLimitVerdict>>
ludomanVerdict(const Billing& billing, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig, std::int64_t delta) noexcept
{
  const std::optional<billing_api::PositiveCents> amount = billing_api::PositiveCents::create(delta).value;
  if (!amount)
  {
    return noVerdict();
  }
  const Funds funds                      = expectValid(FundsValidator::create(Funds::Fields{
                                                         .money_type_id = moneyConfig.money_type_id(),
                                                         .currency_id   = moneyConfig.currency_id(),
                                                         .amount        = *amount,
                                  }),
                                  "Funds");
  const Outcome<LimitCheckAnswer> answer = billing.players().checkLimits(expectValid(LimitCheckRequestValidator::create(LimitCheckRequest::Fields{
                                                                                       .player_id     = player,
                                                                                       .funds         = funds,
                                                                                       .is_withdrawal = true,
                                                                                     }),
                                                                                     "LimitCheckRequest"));
  if (!answer.ok())
  {
    return Outcome<std::optional<WithdrawalLimitVerdict>>::fail(*answer.failure);
  }
  const billing_api::LimitCheckResult result = answer.value->result();
  if (result == billing_api::LimitCheckResult::Updated)
  {
    return noVerdict();
  }
  // TODO(account_service): today a Ludoman hit (or a failed Ludoman check) logs the player out
  // (LogoutByPrmDueToLudoman…), even from the read-only hints; account_service's limit check must keep
  // doing it. Today: BalanceController.cpp:3149-3170.
  const billing_api::WithdrawalErrorCode code = result == billing_api::LimitCheckResult::FailedDueToLudomanDatabase
                                                  ? billing_api::WithdrawalErrorCode::PlayerInLudomanDatabase
                                                : result == billing_api::LimitCheckResult::FailedDueToLudomanDatabaseCheckFailedDueToInternalError
                                                  ? billing_api::WithdrawalErrorCode::PlayerInLudomanDatabaseCheckFailedDueToInternalError
                                                : result == billing_api::LimitCheckResult::FailedDueToLudomanDatabaseCheckFailedDueToExternalError
                                                  ? billing_api::WithdrawalErrorCode::PlayerInLudomanDatabaseCheckFailedDueToExternalError
                                                  : billing_api::WithdrawalErrorCode::InvalidWithdrawalErrorCode;
  return Outcome<std::optional<WithdrawalLimitVerdict>>::of(limitVerdict(result, 0, answer.value->allowed().value(), code));
}

// regex_search that never throws (a pattern Boost.Regex refuses, or one that backtracks too much).
std::optional<bool> searches(const std::string& text, const std::string& pattern) noexcept
{
  try // nothrow: Boost.Regex
  {
    return boost::regex_search(text, boost::regex(pattern));
  }
  catch (const std::exception&)
  {
    return std::nullopt;
  }
}

// The accounts of the player's payment methods (today's getSuccessfulDepositAccounts: every method with
// a non-empty account, whatever its status).
Outcome<std::set<std::string>> depositAccounts(BillingTx& tx, const billing_api::PlayerId& player) noexcept
{
  const Outcome<std::vector<PlayerPaymentMethodData>> methods = storage::paymentMethods(tx, player);
  if (!methods.ok())
  {
    return Outcome<std::set<std::string>>::fail(*methods.failure);
  }
  std::set<std::string> accounts;
  for (const PlayerPaymentMethodData& method : *methods.value)
  {
    if (method.payment_account() && !method.payment_account()->value().empty())
    {
      accounts.insert(method.payment_account()->value());
    }
  }
  return Outcome<std::set<std::string>>::of(std::move(accounts));
}

Failure readFailure(const std::optional<Failure>& failure) noexcept
{
  return failure ? *failure : internal("a read failed without a reason");
}

// Today's checkWithdrawalRequisiteMatch (BalanceController.cpp:3046-3140).
Outcome<std::optional<WithdrawalLimitVerdict>> requisiteVerdict(
  BillingTx& tx, const billing_api::PlayerId& player, const std::string& account, billing_api::PspId provider, const MoneyConfig& moneyConfig) noexcept
{
  if (provider != billing_api::PspId::PayplaceCard && provider != billing_api::PspId::PayplaceIban)
  {
    return noVerdict();
  }
  const Outcome<std::vector<PaymentTransactionData>> deposits = rowsOf(
    tx, player, billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider, moneyConfig.money_type_id(), moneyConfig.currency_id(), std::nullopt);
  if (!deposits.ok())
  {
    return Outcome<std::optional<WithdrawalLimitVerdict>>::fail(readFailure(deposits.failure));
  }
  if (deposits.value->empty())
  {
    return verdictOf(billing_api::LimitCheckResult::FailedDueToNoDeposits, billing_api::WithdrawalErrorCode::WithdrawalNoDeposits);
  }
  const Outcome<std::optional<WithdrawalLimitVerdict>> mismatch = verdictOf(billing_api::LimitCheckResult::FailedDueDepositAndWithdrawalPaymentAccountMismatch,
                                                                            billing_api::WithdrawalErrorCode::WithdrawalCardNotMatchingDeposit);
  if (account.empty())
  {
    // PayplaceCard without a card skips the match; PayplaceIban without an IBAN fails it.
    return provider == billing_api::PspId::PayplaceCard ? noVerdict() : mismatch;
  }
  const Outcome<std::vector<KycCardData>> kycCards = storage::kycCards(tx, player);
  if (!kycCards.ok())
  {
    return Outcome<std::optional<WithdrawalLimitVerdict>>::fail(*kycCards.failure);
  }
  if (provider == billing_api::PspId::PayplaceCard)
  {
    // TODO(billing): review — changed from today: a card shorter than 4 characters threw out_of_range
    // (a 500, bug B19); here its suffix is what there is. Today: BalanceController.cpp:3062-3063.
    const std::uint64_t size = account.size();
    const std::string prefix = std::string(boxpp::slice(account, 0, 6));
    const std::string suffix = std::string(boxpp::slice(account, size >= 4 ? size - 4 : 0));
    bool cardMatchedWithKyc  = false;
    for (const KycCardData& card : *kycCards.value)
    {
      if (card.card_mask() && cardMaskMatchesPrefixSuffix(card.card_mask()->value(), prefix, suffix))
      {
        cardMatchedWithKyc = true;
        break;
      }
    }
    const Outcome<std::set<std::string>> accounts = depositAccounts(tx, player);
    if (!accounts.ok())
    {
      return Outcome<std::optional<WithdrawalLimitVerdict>>::fail(*accounts.failure);
    }
    bool depositMatched = false;
    for (const std::string& stored : *accounts.value)
    {
      depositMatched = depositMatched || cardMaskMatchesCardNumber(stored, account);
    }
    return cardMatchedWithKyc && depositMatched ? noVerdict() : mismatch;
  }
  const std::string ibanMask = maskIban(account);
  bool ibanMatchedWithKyc    = false;
  for (const KycCardData& card : *kycCards.value)
  {
    ibanMatchedWithKyc = ibanMatchedWithKyc || (card.iban_mask() && card.iban_mask()->value() == ibanMask);
  }
  if (ibanMatchedWithKyc)
  {
    return noVerdict();
  }
  const Outcome<std::set<std::string>> accounts = depositAccounts(tx, player);
  if (!accounts.ok())
  {
    return Outcome<std::optional<WithdrawalLimitVerdict>>::fail(*accounts.failure);
  }
  for (const std::string& stored : *accounts.value)
  {
    if (ibanMaskMatchesIban(stored, account))
    {
      return noVerdict();
    }
  }
  return mismatch;
}

// Today's getWithdrawalPaymentProviderLimits + calculateMinWithdrawal (BalanceStorageMysqlImpl.cpp:304-327,
// PlayerData.cpp:1175-1195): the minimum escalates with the player's completed payouts (distinct
// withdrawals with a WithdrawalWebhookApprovedByPaymentProvider row in real money of the currency).
Outcome<std::optional<std::int64_t>>
providerMinimum(BillingTx& tx, const billing_api::PlayerId& player, const std::optional<ProviderHintsData>& hints, billing_api::Currency currency) noexcept
{
  if (!hints || hints->withdrawal_steps().empty())
  {
    return Outcome<std::optional<std::int64_t>>::of(std::nullopt);
  }
  const Outcome<std::vector<PaymentTransactionData>> payouts =
    rowsOf(tx, player, billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider, billing_api::MoneyType::RealMoney, currency, std::nullopt);
  if (!payouts.ok())
  {
    return Outcome<std::optional<std::int64_t>>::fail(readFailure(payouts.failure));
  }
  std::set<std::string> withdrawals;
  for (const PaymentTransactionData& payout : *payouts.value)
  {
    withdrawals.insert(payout.uuid().value());
  }
  return Outcome<std::optional<std::int64_t>>::of(minimumWithdrawal(hints->withdrawal_steps(), withdrawals.size()));
}

// Whether the player ever deposited real money in the base currency (PlayerData::getDepositsSum > 0).
Outcome<bool> hasDepositedInBase(const Billing& billing, BillingTx& tx, const billing_api::PlayerId& player) noexcept
{
  const Outcome<std::vector<PaymentTransactionData>> deposits = rowsOf(tx,
                                                                       player,
                                                                       billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider,
                                                                       billing_api::MoneyType::RealMoney,
                                                                       billing.settings().base_currency(),
                                                                       std::nullopt);
  if (!deposits.ok())
  {
    return Outcome<bool>::fail(readFailure(deposits.failure));
  }
  std::int64_t total = 0;
  for (const PaymentTransactionData& deposit : *deposits.value)
  {
    total += deposit.amount().value();
  }
  return Outcome<bool>::of(total > 0);
}

std::optional<GlobalWindowUsage> usageOf(billing_api::GlobalLimitWindow window, const billing_api::CentsOrZero& limit, std::int64_t total) noexcept
{
  const std::optional<billing_api::Cents> cents = billing_api::Cents::create(total).value;
  if (!cents)
  {
    return std::nullopt;
  }
  return expectValid(GlobalWindowUsageValidator::create(GlobalWindowUsage::Fields{
                       .window = window,
                       .limit  = limit,
                       .total  = *cents,
                     }),
                     "GlobalWindowUsage");
}

} // namespace

Outcome<WithdrawalLimitVerdict> checkWithdrawalLimits(const Billing& billing,
                                                      BillingTx& tx,
                                                      const BillingPlayerProfile& profile,
                                                      std::int64_t available,
                                                      const MoneyConfig& moneyConfig,
                                                      std::int64_t delta,
                                                      billing_api::PspId provider,
                                                      const std::string& externalId) noexcept
{
  const billing_api::PlayerId& player                          = profile.player_id();
  const Outcome<std::optional<WithdrawalLimitVerdict>> ludoman = ludomanVerdict(billing, player, moneyConfig, delta);
  if (!ludoman.ok())
  {
    return Outcome<WithdrawalLimitVerdict>::fail(*ludoman.failure);
  }
  if (*ludoman.value)
  {
    return Outcome<WithdrawalLimitVerdict>::of(**ludoman.value);
  }
  // TODO(billing): the check's limits are for the base currency only (today's "ZP-3422" TODO); kept.
  std::vector<WithdrawalLimitVerdict> verdicts{
    limitVerdict(billing_api::LimitCheckResult::Updated, 0, delta, billing_api::WithdrawalErrorCode::InvalidWithdrawalErrorCode),
  };

  if (provider == billing_api::PspId::PayplaceCard)
  {
    // TODO(billing): billing reads the BIN rule from its own settings (today regex.mastercard_bin), and
    // searches with Boost.Regex instead of std::regex. Today: BalanceController.cpp:2796-2806.
    const std::optional<bool> mastercard = searches(externalId, billing.settings().mastercard_bin_regex());
    if (!mastercard)
    {
      return Outcome<WithdrawalLimitVerdict>::fail(internal("the Mastercard BIN pattern doesn't compile"));
    }
    if (!*mastercard)
    {
      return Outcome<WithdrawalLimitVerdict>::of(
        limitVerdict(billing_api::LimitCheckResult::FailedDueToUnacceptableCard, 0, 0, billing_api::WithdrawalErrorCode::WithdrawalInvalidCardNumber));
    }
  }

  const Outcome<std::optional<WithdrawalLimitVerdict>> requisite = requisiteVerdict(tx, player, externalId, provider, moneyConfig);
  if (!requisite.ok())
  {
    return Outcome<WithdrawalLimitVerdict>::fail(*requisite.failure);
  }
  if (*requisite.value)
  {
    return Outcome<WithdrawalLimitVerdict>::of(**requisite.value);
  }

  const Outcome<std::optional<ProviderHintsData>> hints = storage::hints(tx, provider, moneyConfig.currency_id());
  if (!hints.ok())
  {
    return Outcome<WithdrawalLimitVerdict>::fail(*hints.failure);
  }
  const Outcome<std::optional<std::int64_t>> minimum = providerMinimum(tx, player, *hints.value, moneyConfig.currency_id());
  if (!minimum.ok())
  {
    return Outcome<WithdrawalLimitVerdict>::fail(*minimum.failure);
  }
  const std::int64_t maximum                 = *hints.value ? (*hints.value)->max_withdrawal().value() : 0;
  const WithdrawalLimitVerdict providerLimit = providerLimitVerdict(delta, *minimum.value, maximum);
  if (isCriticalFail(providerLimit.result()))
  {
    return Outcome<WithdrawalLimitVerdict>::of(providerLimit);
  }
  verdicts.push_back(providerLimit);

  if (profile.is_bonus_player() && available >= delta)
  {
    const Outcome<bool> deposited = hasDepositedInBase(billing, tx, player);
    if (!deposited.ok())
    {
      return Outcome<WithdrawalLimitVerdict>::fail(*deposited.failure);
    }
    // TODO(billing): billing reads the remainder and the bonus minimum from its own settings (today
    // limits.global.withdrawal.remainder and .minimum_w_bonus), and whether the player got a sign-up bonus
    // from account_service's profile. Today: BalanceController.cpp:3396-3440.
    const std::optional<WithdrawalLimitVerdict> remainder = remainderVerdict(true,
                                                                             available,
                                                                             delta,
                                                                             *deposited.value,
                                                                             *minimum.value,
                                                                             billing.settings().withdrawal_minimum_with_bonus().value(),
                                                                             billing.settings().withdrawal_remainder().value());
    // TODO(billing): today's early return for a critical remainder result tests the provider's result
    // instead, so a critical remainder never returns early; it is the smallest verdict anyway (corrected
    // 0). Kept. Today: BalanceController.cpp:2831.
    if (remainder)
    {
      verdicts.push_back(*remainder);
    }
  }

  if (const std::optional<WithdrawalLimitVerdict> lowBalance = lowBalanceVerdict(available, delta))
  {
    verdicts.push_back(*lowBalance);
  }

  const Outcome<std::vector<GlobalWindowUsage>> usages = globalWithdrawalUsage(billing.settings(), tx, player, moneyConfig);
  if (!usages.ok())
  {
    return Outcome<WithdrawalLimitVerdict>::fail(*usages.failure);
  }
  if (const std::optional<WithdrawalLimitVerdict> global = globalLimitVerdict(*usages.value, delta))
  {
    if (isCriticalFail(global->result()))
    {
      return Outcome<WithdrawalLimitVerdict>::of(*global);
    }
    verdicts.push_back(*global);
  }
  return Outcome<WithdrawalLimitVerdict>::of(smallestVerdict(verdicts));
}

Outcome<std::vector<GlobalWindowUsage>>
globalWithdrawalUsage(const BillingSettings& settings, BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) noexcept
{
  const GlobalLimitSettings& limits = settings.global_withdrawal_limits();
  const std::vector<std::pair<billing_api::GlobalLimitWindow, std::optional<billing_api::CentsOrZero>>> windows{
    {billing_api::GlobalLimitWindow::Daily, limits.daily()},
    {billing_api::GlobalLimitWindow::Weekly, limits.weekly()},
    {billing_api::GlobalLimitWindow::Monthly, limits.monthly()},
  };
  std::vector<GlobalWindowUsage> usages;
  for (const std::pair<billing_api::GlobalLimitWindow, std::optional<billing_api::CentsOrZero>>& window : windows)
  {
    if (!window.second)
    {
      continue;
    }
    const std::chrono::days length = window.first == billing_api::GlobalLimitWindow::Daily    ? std::chrono::days(1)
                                     : window.first == billing_api::GlobalLimitWindow::Weekly ? std::chrono::days(7)
                                                                                              : std::chrono::days(31);
    // TODO(billing): today the window counts rows created strictly after now − window, compared in the
    // database server's time zone (B19); here at or after, in UTC. Today: WithdrawalAPI.cpp:2590-2596,
    // BalanceController.cpp:3333-3335.
    // TODO(billing): only completed payouts count, so withdrawals in flight can pass the caps together
    // (bug B20); kept.
    const Outcome<std::vector<PaymentTransactionData>> payouts = rowsOf(tx,
                                                                        player,
                                                                        billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
                                                                        moneyConfig.money_type_id(),
                                                                        moneyConfig.currency_id(),
                                                                        std::chrono::system_clock::now() - length);
    if (!payouts.ok())
    {
      return Outcome<std::vector<GlobalWindowUsage>>::fail(readFailure(payouts.failure));
    }
    std::int64_t total = 0;
    for (const PaymentTransactionData& payout : *payouts.value)
    {
      total += payout.amount().value();
    }
    if (const std::optional<GlobalWindowUsage> usage = usageOf(window.first, *window.second, total))
    {
      usages.push_back(*usage);
    }
  }
  return Outcome<std::vector<GlobalWindowUsage>>::of(std::move(usages));
}

} // namespace billing::withdrawals
