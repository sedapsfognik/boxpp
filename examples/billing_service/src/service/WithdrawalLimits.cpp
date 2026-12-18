#include "billing/players/PlayerDirectory.hpp"
#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/withdrawals/GlobalWindowUsageValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/LimitRules.hpp"
#include "logic/withdrawals/RequisiteMasks.hpp"
#include "service/BillingService.hpp"
#include "storage/BillingTx.hpp"

#include <chrono>
#include <set>
#include <utility>

#include <boost/regex.hpp>
#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::withdrawals
{

namespace
{

boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>> noVerdict() noexcept
{
  return boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>>::of(std::nullopt);
}

boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>> getVerdictOf(billing_api::LimitCheckResult result, billing_api::WithdrawalErrorCode code) noexcept
{
  return boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>>::of(getLimitVerdict(result, 0, 0, code));
}

// The rows of `types` of a money config (newest first), all time.
boxpp::ServiceResult<std::vector<PaymentTransactionData>> getRows(billing::BillingTx& tx,
                                                                  const billing_api::PlayerId& player,
                                                                  billing_api::TransactionType type,
                                                                  billing_api::MoneyType moneyType,
                                                                  billing_api::Currency currency,
                                                                  std::optional<std::chrono::system_clock::time_point> since) noexcept
{
  const boxpp::StorageResult<std::vector<PaymentTransactionData>> playerRows = tx.getPlayerRows(player, {type}, since);
  if (!playerRows.ok())
  {
    return boxpp::ServiceResult<std::vector<PaymentTransactionData>>::ofError(boxpp::errorOf(playerRows));
  }

  std::vector<PaymentTransactionData> kept;
  for (const PaymentTransactionData& row : *playerRows.value)
  {
    if (row.moneyTypeId() == moneyType && row.currencyId() == currency)
    {
      kept.push_back(row);
    }
  }

  return boxpp::ServiceResult<std::vector<PaymentTransactionData>>::of(std::move(kept));
}

// Today's Ludoman check through account_service (BalanceController.cpp:3142-3178).
boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>>
getLudomanVerdict(const billing::PlayerDirectory& players, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig, std::int64_t delta) noexcept
{
  const std::optional<billing_api::PositiveCents> amount = billing_api::PositiveCents::create(delta).value;
  if (!amount)
  {
    return noVerdict();
  }

  const Funds funds = expectValid(FundsValidator::create({
                                    .moneyTypeId = moneyConfig.moneyTypeId(),
                                    .currencyId  = moneyConfig.currencyId(),
                                    .amount      = *amount,
                                  }),
                                  "Funds");

  const boxpp::ServiceResult<LimitCheckAnswer> answer = players.checkLimits({
    .playerId     = player,
    .funds        = funds,
    .isWithdrawal = true,
  });

  if (!answer.ok())
  {
    return boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>>::ofError(*answer.error);
  }

  const billing_api::LimitCheckResult result = answer.value->result();
  if (result == billing_api::LimitCheckResult::Updated)
  {
    return noVerdict();
  }

  // TODO(account_service): today a Ludoman hit (or a failed Ludoman check) logs the player out
  // (LogoutByPrmDueToLudoman…), even from the read-only hints; account_service's limit check must keep
  // doing it. Today: BalanceController.cpp:3149-3170.
  // Another result has no code (today's 0, InvalidWithdrawalErrorCode).
  const std::optional<billing_api::WithdrawalErrorCode> code =
    result == billing_api::LimitCheckResult::FailedDueToLudomanDatabase ? std::optional(billing_api::WithdrawalErrorCode::PlayerInLudomanDatabase)
    : result == billing_api::LimitCheckResult::FailedDueToLudomanDatabaseCheckFailedDueToInternalError
      ? std::optional(billing_api::WithdrawalErrorCode::PlayerInLudomanDatabaseCheckFailedDueToInternalError)
    : result == billing_api::LimitCheckResult::FailedDueToLudomanDatabaseCheckFailedDueToExternalError
      ? std::optional(billing_api::WithdrawalErrorCode::PlayerInLudomanDatabaseCheckFailedDueToExternalError)
      : std::nullopt;

  return boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>>::of(getLimitVerdict(result, 0, answer.value->allowed().value(), code));
}

// regex_search that never throws (a pattern Boost.Regex refuses, or one that backtracks too much).
std::optional<bool> getSearches(const std::string& text, const std::string& pattern) noexcept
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
boxpp::ServiceResult<std::set<std::string>> getDepositAccounts(billing::BillingTx& tx, const billing_api::PlayerId& player) noexcept
{
  const boxpp::StorageResult<std::vector<PlayerPaymentMethodData>> paymentMethods = tx.getPaymentMethods(player);
  if (!paymentMethods.ok())
  {
    return boxpp::ServiceResult<std::set<std::string>>::ofError(boxpp::errorOf(paymentMethods));
  }

  std::set<std::string> accounts;
  for (const PlayerPaymentMethodData& method : *paymentMethods.value)
  {
    if (method.paymentAccount() && !method.paymentAccount()->value().empty())
    {
      accounts.insert(method.paymentAccount()->value());
    }
  }

  return boxpp::ServiceResult<std::set<std::string>>::of(std::move(accounts));
}

boxpp::ServiceError readFailure(const std::optional<boxpp::ServiceError>& failure) noexcept
{
  return failure ? *failure : internal("a read failed without a reason");
}

// Today's checkWithdrawalRequisiteMatch (BalanceController.cpp:3046-3140).
boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>> getRequisiteVerdict(
  billing::BillingTx& tx, const billing_api::PlayerId& player, const std::string& account, billing_api::PspId psp, const MoneyConfig& moneyConfig) noexcept
{
  if (psp != billing_api::PspId::PayplaceCard && psp != billing_api::PspId::PayplaceIban)
  {
    return noVerdict();
  }

  const boxpp::ServiceResult<std::vector<PaymentTransactionData>> rows = getRows(
    tx, player, billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider, moneyConfig.moneyTypeId(), moneyConfig.currencyId(), std::nullopt);

  if (!rows.ok())
  {
    return boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>>::ofError(readFailure(rows.error));
  }

  if (rows.value->empty())
  {
    return getVerdictOf(billing_api::LimitCheckResult::FailedDueToNoDeposits, billing_api::WithdrawalErrorCode::WithdrawalNoDeposits);
  }

  const boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>> verdictOf = getVerdictOf(
    billing_api::LimitCheckResult::FailedDueDepositAndWithdrawalPaymentAccountMismatch, billing_api::WithdrawalErrorCode::WithdrawalCardNotMatchingDeposit);

  if (account.empty())
  {
    // PayplaceCard without a card skips the match; PayplaceIban without an IBAN fails it.
    return psp == billing_api::PspId::PayplaceCard ? noVerdict() : verdictOf;
  }

  const boxpp::StorageResult<std::vector<KycCardData>> kycCards = tx.getKycCards(player);
  if (!kycCards.ok())
  {
    return boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>>::ofError(boxpp::errorOf(kycCards));
  }

  if (psp == billing_api::PspId::PayplaceCard)
  {
    // TODO(billing): review — changed from today: a card shorter than 4 characters threw out_of_range
    // (a 500, bug B19); here its suffix is what there is. Today: BalanceController.cpp:3062-3063.
    const std::uint64_t size = account.size();
    const std::string prefix = std::string(boxpp::slice(account, 0, 6));
    const std::string suffix = std::string(boxpp::slice(account, size >= 4 ? size - 4 : 0));
    bool cardMatchedWithKyc  = false;
    for (const KycCardData& card : *kycCards.value)
    {
      if (card.cardMask() && cardMaskMatchesPrefixSuffix(card.cardMask()->value(), prefix, suffix))
      {
        cardMatchedWithKyc = true;
        break;
      }
    }

    const boxpp::ServiceResult<std::set<std::string>> depositAccounts = getDepositAccounts(tx, player);
    if (!depositAccounts.ok())
    {
      return boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>>::ofError(*depositAccounts.error);
    }

    bool depositMatched = false;
    for (const std::string& stored : *depositAccounts.value)
    {
      depositMatched = depositMatched || cardMaskMatchesCardNumber(stored, account);
    }

    return cardMatchedWithKyc && depositMatched ? noVerdict() : verdictOf;
  }

  const std::string maskIban = getMaskIban(account);
  bool ibanMatchedWithKyc    = false;
  for (const KycCardData& card : *kycCards.value)
  {
    ibanMatchedWithKyc = ibanMatchedWithKyc || (card.ibanMask() && card.ibanMask()->value() == maskIban);
  }

  if (ibanMatchedWithKyc)
  {
    return noVerdict();
  }

  const boxpp::ServiceResult<std::set<std::string>> depositAccounts = getDepositAccounts(tx, player);
  if (!depositAccounts.ok())
  {
    return boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>>::ofError(*depositAccounts.error);
  }

  for (const std::string& stored : *depositAccounts.value)
  {
    if (ibanMaskMatchesIban(stored, account))
    {
      return noVerdict();
    }
  }

  return verdictOf;
}

// Today's getWithdrawalPspLimits + calculateMinWithdrawal (BalanceStorageMysqlImpl.cpp:304-327,
// PlayerData.cpp:1175-1195): the minimum escalates with the player's completed payouts (distinct
// withdrawals with a WithdrawalWebhookApprovedByPaymentProvider row in real money of the currency).
boxpp::ServiceResult<std::optional<std::int64_t>>
getPspMinimum(billing::BillingTx& tx, const billing_api::PlayerId& player, const std::optional<PspHintsData>& hints, billing_api::Currency currency) noexcept
{
  if (!hints || hints->withdrawalSteps().empty())
  {
    return boxpp::ServiceResult<std::optional<std::int64_t>>::of(std::nullopt);
  }

  const boxpp::ServiceResult<std::vector<PaymentTransactionData>> payouts =
    getRows(tx, player, billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider, billing_api::MoneyType::RealMoney, currency, std::nullopt);

  if (!payouts.ok())
  {
    return boxpp::ServiceResult<std::optional<std::int64_t>>::ofError(readFailure(payouts.error));
  }

  std::set<std::string> withdrawals;
  for (const PaymentTransactionData& payout : *payouts.value)
  {
    withdrawals.insert(payout.uuid().value());
  }

  return boxpp::ServiceResult<std::optional<std::int64_t>>::of(getMinimumWithdrawal(hints->withdrawalSteps(), withdrawals.size()));
}

// Whether the player ever deposited real money in the base currency (PlayerData::getDepositsSum > 0).
boxpp::ServiceResult<bool> hasDepositedInBase(const BillingSettings& settings, billing::BillingTx& tx, const billing_api::PlayerId& player) noexcept
{
  const boxpp::ServiceResult<std::vector<PaymentTransactionData>> rows = getRows(tx,
                                                                                 player,
                                                                                 billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider,
                                                                                 billing_api::MoneyType::RealMoney,
                                                                                 settings.baseCurrency(),
                                                                                 std::nullopt);

  if (!rows.ok())
  {
    return boxpp::ServiceResult<bool>::ofError(readFailure(rows.error));
  }

  std::int64_t total = 0;
  for (const PaymentTransactionData& deposit : *rows.value)
  {
    total += deposit.amount().value();
  }

  return boxpp::ServiceResult<bool>::of(total > 0);
}

std::optional<GlobalWindowUsage> getUsage(billing_api::GlobalLimitWindow window, const billing_api::CentsOrZero& limit, std::int64_t total) noexcept
{
  const std::optional<billing_api::Cents> cents = billing_api::Cents::create(total).value;
  if (!cents)
  {
    return std::nullopt;
  }

  return expectValid(GlobalWindowUsageValidator::create({
                       .window = window,
                       .limit  = limit,
                       .total  = *cents,
                     }),
                     "GlobalWindowUsage");
}

} // namespace

} // namespace billing::withdrawals

boxpp::ServiceResult<WithdrawalLimitVerdict> BillingService::checkWithdrawalLimits(const billing::PlayerDirectory& players,
                                                                                   const BillingSettings& settings,
                                                                                   billing::BillingTx& tx,
                                                                                   const BillingPlayerProfile& profile,
                                                                                   std::int64_t available,
                                                                                   const MoneyConfig& moneyConfig,
                                                                                   std::int64_t delta,
                                                                                   billing_api::PspId psp,
                                                                                   const std::string& externalId) noexcept
{
  const billing_api::PlayerId& playerId                                     = profile.playerId();
  const boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>> ludoman = billing::withdrawals::getLudomanVerdict(players, playerId, moneyConfig, delta);
  if (!ludoman.ok())
  {
    return boxpp::ServiceResult<WithdrawalLimitVerdict>::ofError(*ludoman.error);
  }

  if (*ludoman.value)
  {
    return boxpp::ServiceResult<WithdrawalLimitVerdict>::of(**ludoman.value);
  }

  // TODO(billing): the check's limits are for the base currency only (today's "ZP-3422" TODO); kept.
  std::vector<WithdrawalLimitVerdict> verdicts{
    billing::withdrawals::getLimitVerdict(billing_api::LimitCheckResult::Updated, 0, delta, std::nullopt),
  };

  if (psp == billing_api::PspId::PayplaceCard)
  {
    // TODO(billing): billing reads the BIN rule from its own settings (today regex.mastercard_bin), and
    // searches with Boost.Regex instead of std::regex. Today: BalanceController.cpp:2796-2806.
    const std::optional<bool> mastercard = billing::withdrawals::getSearches(externalId, settings.mastercardBinRegex());
    if (!mastercard)
    {
      return boxpp::ServiceResult<WithdrawalLimitVerdict>::ofError(billing::internal("the Mastercard BIN pattern doesn't compile"));
    }

    if (!*mastercard)
    {
      return boxpp::ServiceResult<WithdrawalLimitVerdict>::of(billing::withdrawals::getLimitVerdict(
        billing_api::LimitCheckResult::FailedDueToUnacceptableCard, 0, 0, billing_api::WithdrawalErrorCode::WithdrawalInvalidCardNumber));
    }
  }

  const boxpp::ServiceResult<std::optional<WithdrawalLimitVerdict>> requisite =
    billing::withdrawals::getRequisiteVerdict(tx, playerId, externalId, psp, moneyConfig);

  if (!requisite.ok())
  {
    return boxpp::ServiceResult<WithdrawalLimitVerdict>::ofError(*requisite.error);
  }

  if (*requisite.value)
  {
    return boxpp::ServiceResult<WithdrawalLimitVerdict>::of(**requisite.value);
  }

  const boxpp::StorageResult<std::optional<PspHintsData>> hints = tx.getHints(psp, moneyConfig.currencyId());
  if (!hints.ok())
  {
    return boxpp::ServiceResult<WithdrawalLimitVerdict>::ofError(boxpp::errorOf(hints));
  }

  const boxpp::ServiceResult<std::optional<std::int64_t>> minimum = billing::withdrawals::getPspMinimum(tx, playerId, *hints.value, moneyConfig.currencyId());
  if (!minimum.ok())
  {
    return boxpp::ServiceResult<WithdrawalLimitVerdict>::ofError(*minimum.error);
  }

  const std::int64_t maximum            = *hints.value ? (*hints.value)->maxWithdrawal().value() : 0;
  const WithdrawalLimitVerdict pspLimit = billing::withdrawals::getPspLimitVerdict(delta, *minimum.value, maximum);
  if (billing::withdrawals::isCriticalFail(pspLimit.result()))
  {
    return boxpp::ServiceResult<WithdrawalLimitVerdict>::of(pspLimit);
  }

  verdicts.push_back(pspLimit);

  if (profile.isBonusPlayer() && available >= delta)
  {
    const boxpp::ServiceResult<bool> deposited = billing::withdrawals::hasDepositedInBase(settings, tx, playerId);
    if (!deposited.ok())
    {
      return boxpp::ServiceResult<WithdrawalLimitVerdict>::ofError(*deposited.error);
    }

    // TODO(billing): billing reads the remainder and the bonus minimum from its own settings (today
    // limits.global.withdrawal.remainder and .minimum_w_bonus), and whether the player got a sign-up bonus
    // from account_service's profile. Today: BalanceController.cpp:3396-3440.
    const std::optional<WithdrawalLimitVerdict> remainder = billing::withdrawals::getRemainderVerdict(
      true, available, delta, *deposited.value, *minimum.value, settings.withdrawalMinimumWithBonus().value(), settings.withdrawalRemainder().value());

    // TODO(billing): today's early return for a critical remainder result tests the provider's result
    // instead, so a critical remainder never returns early; it is the smallest verdict anyway (corrected
    // 0). Kept. Today: BalanceController.cpp:2831.
    if (remainder)
    {
      verdicts.push_back(*remainder);
    }
  }

  if (const std::optional<WithdrawalLimitVerdict> lowBalance = billing::withdrawals::getLowBalanceVerdict(available, delta))
  {
    verdicts.push_back(*lowBalance);
  }

  const boxpp::ServiceResult<std::vector<GlobalWindowUsage>> globalWithdrawalUsage = getGlobalWithdrawalUsage(settings, tx, playerId, moneyConfig);
  if (!globalWithdrawalUsage.ok())
  {
    return boxpp::ServiceResult<WithdrawalLimitVerdict>::ofError(*globalWithdrawalUsage.error);
  }

  if (const std::optional<WithdrawalLimitVerdict> global = billing::withdrawals::getGlobalLimitVerdict(*globalWithdrawalUsage.value, delta))
  {
    if (billing::withdrawals::isCriticalFail(global->result()))
    {
      return boxpp::ServiceResult<WithdrawalLimitVerdict>::of(*global);
    }

    verdicts.push_back(*global);
  }

  return boxpp::ServiceResult<WithdrawalLimitVerdict>::of(billing::withdrawals::getSmallestVerdict(verdicts));
}

boxpp::ServiceResult<std::vector<GlobalWindowUsage>> BillingService::getGlobalWithdrawalUsage(const BillingSettings& settings,
                                                                                              billing::BillingTx& tx,
                                                                                              const billing_api::PlayerId& player,
                                                                                              const MoneyConfig& moneyConfig) noexcept
{
  const GlobalLimitSettings& globalWithdrawalLimits = settings.globalWithdrawalLimits();
  const std::vector<std::pair<billing_api::GlobalLimitWindow, std::optional<billing_api::CentsOrZero>>> windows{
    {billing_api::GlobalLimitWindow::Daily, globalWithdrawalLimits.daily()},
    {billing_api::GlobalLimitWindow::Weekly, globalWithdrawalLimits.weekly()},
    {billing_api::GlobalLimitWindow::Monthly, globalWithdrawalLimits.monthly()},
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
    const boxpp::ServiceResult<std::vector<PaymentTransactionData>> payouts =
      billing::withdrawals::getRows(tx,
                                    player,
                                    billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
                                    moneyConfig.moneyTypeId(),
                                    moneyConfig.currencyId(),
                                    std::chrono::system_clock::now() - length);

    if (!payouts.ok())
    {
      return boxpp::ServiceResult<std::vector<GlobalWindowUsage>>::ofError(billing::withdrawals::readFailure(payouts.error));
    }

    std::int64_t total = 0;
    for (const PaymentTransactionData& payout : *payouts.value)
    {
      total += payout.amount().value();
    }

    if (const std::optional<GlobalWindowUsage> usage = billing::withdrawals::getUsage(window.first, *window.second, total))
    {
      usages.push_back(*usage);
    }
  }

  return boxpp::ServiceResult<std::vector<GlobalWindowUsage>>::of(std::move(usages));
}
