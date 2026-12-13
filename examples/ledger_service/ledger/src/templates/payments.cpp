#include "ledger/templates/payments.h"

#include "generated/cpp/enums/PaymentProvider.hpp"
#include "generated/cpp/types/RefId.hpp"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <initializer_list>

namespace ledger::templates
{

namespace
{

using ledger_api::PaymentProvider;
using ledger_api::RefId;

using R    = Result<JournalEntrySpec>;
using Line = Result<std::optional<TransferLine>>;

// The error of the first part a template couldn't build.
template<class... T>
std::string firstError(const Result<T>&... parts) noexcept
{
  std::string error;
  const auto keep = [&error](const bool ok, const std::string& why) noexcept
  {
    if (error.empty() && !ok)
    {
      error = why;
    }
  };
  (keep(parts.ok(), parts.error), ...);
  return error;
}

// The key of a payment entry: "{transaction uuid}:{money-moving state}", the extras' state when they
// name one, else the operation's own.
template<class E>
Result<IdempotencyKey> paymentKey(const boxpp::Uuid& transaction, const std::optional<E>& extras, const std::string& own) noexcept
{
  const std::string state = extras && extras->state() ? extras->state()->value() : own;
  return made(IdempotencyKey::create(transaction.value() + ":" + state));
}

// The links of a payment entry: its transaction, the platform's state row and the provider's own
// transaction id, each when there is one.
Result<std::vector<JournalEntryLink>>
paymentLinks(const boxpp::Uuid& transaction, const std::optional<RefId>& stateRow, const std::optional<RefId>& providerTx) noexcept
{
  const std::vector<std::pair<LinkType, std::optional<std::string>>> refs{
    {LinkType::PaymentTransaction, transaction.value()},
    {LinkType::PaymentTransactionState, stateRow ? std::optional<std::string>(stateRow->value()) : std::nullopt},
    {LinkType::ProviderTx, providerTx ? std::optional<std::string>(providerTx->value()) : std::nullopt},
  };
  std::vector<JournalEntryLink> links;
  for (const auto& [type, ref] : refs)
  {
    if (!ref)
    {
      continue;
    }
    const auto built = link(type, *ref);
    if (!built.value)
    {
      return Result<std::vector<JournalEntryLink>>::fail(built.error);
    }
    links.push_back(*built.value);
  }
  return Result<std::vector<JournalEntryLink>>::of(std::move(links));
}

template<class P, class E>
Result<std::vector<JournalEntryLink>> paymentLinks(const P& request, const std::optional<E>& extras) noexcept
{
  return paymentLinks(request.transaction_id(), extras ? extras->state_row_id() : std::nullopt, request.provider_tx_id());
}

Result<Account> available(const PlayerId& player, const MoneyConfig& money) noexcept
{
  return playerAccount(AccountType::PlayerAvailable, player, money);
}

Result<Account> debtAccount(const PlayerId& player, const MoneyConfig& money) noexcept
{
  return playerAccount(AccountType::PlayerDebt, player, money);
}

Result<Account> pending(const PlayerId& player, const MoneyConfig& money) noexcept
{
  return playerAccount(AccountType::PlayerPendingWithdrawal, player, money);
}

// A provider's clearing account: its ref is the provider's name.
Result<Account> clearing(const PaymentProvider provider, const MoneyConfig& money) noexcept
{
  return houseAccount(AccountType::ProviderClearing, money, ledger_api::toStringStd(provider));
}

// A fixed transfer, none for 0 (an absent fee, tax or forfeiture).
Line part(const Result<Account>& from, const Result<Account>& to, const Amount amount) noexcept
{
  if (amount == 0)
  {
    return Line::of(std::nullopt);
  }
  const auto line = transfer(from, to, amount);
  return line.value ? Line::of(*line.value) : Line::fail(line.error);
}

// The fixed transfers there are, or the first refusal.
Result<std::vector<TransferLine>> lines(std::initializer_list<Line> parts) noexcept
{
  std::vector<TransferLine> out;
  for (const auto& p : parts)
  {
    if (!p.value)
    {
      return Result<std::vector<TransferLine>>::fail(p.error);
    }
    if (*p.value)
    {
      out.push_back(**p.value);
    }
  }
  return Result<std::vector<TransferLine>>::of(std::move(out));
}

Amount amountOf(const std::optional<Funds>& funds) noexcept
{
  return funds ? funds->amount().value() : 0;
}

// Whether an optional amount is absent or in `money`.
bool isIn(const std::optional<Funds>& funds, const MoneyConfig& money) noexcept
{
  return !funds || moneyOf(*funds) == money;
}

Amount debtOf(const BalanceView& v, const Account& debt) noexcept
{
  return std::max<Amount>(0, -v.balance(debt));
}

// `amount` coming from `from`, split between the player's debt and available money.
Plan creditRepayingDebt(const BalanceView& v, const Account& from, const Account& debt, const Account& available, const Amount amount) noexcept
{
  const Amount repay = std::min(amount, debtOf(v, debt));
  return moves({transferIfAny(from, debt, repay), transferIfAny(from, available, amount - repay)});
}

std::string args(std::initializer_list<std::string> parts) noexcept
{
  std::string s;
  for (const auto& p : parts)
  {
    s += p + ";";
  }
  return s;
}

} // namespace

namespace deposit
{

R approved(const DepositApproved& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig money                     = moneyOf(request.funds());
  const Amount amount                         = request.funds().amount().value();
  const std::optional<Funds> houseAbsorbedFee = extras ? extras->house_absorbed_fee() : std::nullopt;
  if (!isIn(houseAbsorbedFee, money))
  {
    return R::fail("the absorbed fee must be in the deposit's money type and currency");
  }
  const auto key       = paymentKey(request.transaction_id(), extras, "deposit_approved");
  const auto links     = paymentLinks(request, extras);
  const auto from      = clearing(request.provider(), money);
  const auto debt      = debtAccount(request.player_id(), money);
  const auto avail     = available(request.player_id(), money);
  const auto transfers = lines({
    part(houseAccount(AccountType::HousePspFeeExpense, money, ledger_api::toStringStd(request.provider())), from, amountOf(houseAbsorbedFee)),
  });
  if (!key.value || !links.value || !from.value || !debt.value || !avail.value || !transfers.value)
  {
    return R::fail(firstError(key, links, from, debt, avail, transfers));
  }
  return spec(
    {
      .template_id      = JournalTemplate::DepositApproved,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DepositApproveByPp,
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .transfers        = *transfers.value,
      .reads            = {*debt.value, *avail.value, *from.value},
      .planner_input    = args({std::to_string(request.player_id().value()), ledger_api::toStringStd(request.provider()), std::to_string(amount)}),
    },
    [from = *from.value, debt = *debt.value, avail = *avail.value, amount](const BalanceView& v) noexcept
    {
      return creditRepayingDebt(v, from, debt, avail, amount);
    });
}

R held(const DepositHeld& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto key          = paymentKey(request.transaction_id(), extras, "deposit_held");
  const auto links        = paymentLinks(request, extras);
  const auto transfers    = lines({
    part(clearing(request.provider(), money),
         playerAccount(AccountType::PlayerDepositHold, request.player_id(), money, request.transaction_id().value()),
         request.funds().amount().value()),
  });
  if (!key.value || !links.value || !transfers.value)
  {
    return R::fail(firstError(key, links, transfers));
  }
  return spec({
    .template_id      = JournalTemplate::DepositHeld,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::DepositHeld,
    .idempotency_key  = *key.value,
    .links            = *links.value,
    .transfers        = *transfers.value,
  });
}

R released(const DepositReleased& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig& money      = request.money_config();
  const std::string transaction = request.transaction_id().value();
  const auto key                = paymentKey(request.transaction_id(), extras, "deposit_released");
  const auto links              = paymentLinks(request, extras);
  const auto hold               = playerAccount(AccountType::PlayerDepositHold, request.player_id(), money, transaction);
  const auto debt               = debtAccount(request.player_id(), money);
  const auto avail              = available(request.player_id(), money);
  if (!key.value || !links.value || !hold.value || !debt.value || !avail.value)
  {
    return R::fail(firstError(key, links, hold, debt, avail));
  }
  return spec(
    {
      .template_id      = JournalTemplate::DepositReleased,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DepositReleased,
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .reads            = {*hold.value, *debt.value, *avail.value},
      .planner_input    = args({std::to_string(request.player_id().value()), transaction}),
      .close_after      = {*hold.value},
    },
    [hold = *hold.value, debt = *debt.value, avail = *avail.value, transaction](const BalanceView& v) noexcept
    {
      const Amount held = v.balance(hold);
      return held <= 0 ? rejected("nothing held for " + transaction) : creditRepayingDebt(v, hold, debt, avail, held);
    });
}

R refunded(const DepositRefunded& request, const std::optional<DepositExtras>& extras) noexcept
{
  const MoneyConfig& money      = request.money_config();
  const std::string transaction = request.transaction_id().value();
  const auto key                = paymentKey(request.transaction_id(), extras, "deposit_refunded");
  const auto links              = paymentLinks(request, extras);
  const auto hold               = playerAccount(AccountType::PlayerDepositHold, request.player_id(), money, transaction);
  const auto to                 = clearing(request.provider(), money);
  if (!key.value || !links.value || !hold.value || !to.value)
  {
    return R::fail(firstError(key, links, hold, to));
  }
  return spec(
    {
      .template_id      = JournalTemplate::DepositRefunded,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .reads            = {*hold.value, *to.value},
      .planner_input    = args({std::to_string(request.player_id().value()), transaction, ledger_api::toStringStd(request.provider())}),
      .close_after      = {*hold.value},
    },
    [hold = *hold.value, to = *to.value, transaction](const BalanceView& v) noexcept
    {
      const Amount held = v.balance(hold);
      return held <= 0 ? rejected("nothing held for " + transaction) : moves({transferIfAny(hold, to, held)});
    });
}

R chargedBack(const DepositChargedBack& request) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const Amount amount     = request.funds().amount().value();
  const auto key          = made(IdempotencyKey::create(request.transaction_id().value() + ":chargeback:" + request.provider_status().value()));
  const auto links        = paymentLinks(request.transaction_id(), std::nullopt, request.provider_tx_id());
  const auto avail        = available(request.player_id(), money);
  const auto debt         = debtAccount(request.player_id(), money);
  const auto to           = clearing(request.provider(), money);
  if (!key.value || !links.value || !avail.value || !debt.value || !to.value)
  {
    return R::fail(firstError(key, links, avail, debt, to));
  }
  return spec(
    {
      .template_id      = JournalTemplate::DepositChargedBack,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DepositChargedBack,
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .reads            = {*avail.value, *debt.value, *to.value},
      .planner_input    = args({std::to_string(request.player_id().value()), ledger_api::toStringStd(request.provider()), std::to_string(amount)}),
    },
    [amount, avail = *avail.value, debt = *debt.value, to = *to.value](const BalanceView& v) noexcept
    {
      const Amount fromAvailable = std::min(amount, std::max<Amount>(0, v.balance(avail)));
      return moves({transferIfAny(avail, to, fromAvailable), transferIfAny(debt, to, amount - fromAvailable)});
    });
}

} // namespace deposit

namespace withdrawal
{

R requested(const WithdrawalRequested& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  if (!isIn(request.bonus_forfeiture(), money))
  {
    return R::fail("the bonus forfeiture must be in the withdrawal's money type and currency");
  }
  const auto key       = paymentKey(request.transaction_id(), extras, "withdrawal_requested");
  const auto links     = paymentLinks(request, extras);
  const auto from      = available(request.player_id(), money);
  const auto transfers = lines({
    part(from, pending(request.player_id(), money), request.funds().amount().value()),
    part(from, houseAccount(AccountType::HouseBonusForfeit, money), amountOf(request.bonus_forfeiture())),
  });
  if (!key.value || !links.value || !transfers.value)
  {
    return R::fail(firstError(key, links, transfers));
  }
  return spec({
    .template_id      = JournalTemplate::WithdrawalRequested,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::WithdrawalRequestByPlayer,
    .idempotency_key  = *key.value,
    .links            = *links.value,
    .transfers        = *transfers.value,
  });
}

R paid(const WithdrawalPaid& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig money                              = moneyOf(request.funds());
  const Amount amount                                  = request.funds().amount().value();
  const std::optional<Funds> tax                       = extras ? extras->tax() : std::nullopt;
  const std::optional<ledger_api::CountryCode> country = extras ? extras->tax_country() : std::nullopt;
  if (!isIn(request.fee_to_house(), money) || !isIn(tax, money))
  {
    return R::fail("fee and tax must be in the withdrawal's money type and currency");
  }
  const Amount fee   = amountOf(request.fee_to_house());
  const Amount taxed = amountOf(tax);
  // fee >= amount first, so amount - fee can't overflow; fee + tax could.
  if (fee < 0 || taxed < 0 || fee >= amount || taxed >= amount - fee)
  {
    return R::fail("fee and tax must be >= 0 and below the amount");
  }
  if (taxed > 0 && !country)
  {
    return R::fail("tax needs a country");
  }
  const auto key   = paymentKey(request.transaction_id(), extras, "withdrawal_paid");
  const auto links = paymentLinks(request, extras);
  const auto from  = pending(request.player_id(), money);
  // Zero-amount parts are left out: a transfer moves something.
  const auto transfers = lines({
    part(from, clearing(request.provider(), money), amount - fee - taxed),
    part(from, houseAccount(AccountType::HouseFeeIncome, money, "0"), fee),
    part(from, houseAccount(AccountType::TaxPayable, money, country ? country->value() : std::string()), taxed),
  });
  if (!key.value || !links.value || !transfers.value)
  {
    return R::fail(firstError(key, links, transfers));
  }
  return spec({
    .template_id      = JournalTemplate::WithdrawalPaid,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::WithdrawalApproveByPp,
    .idempotency_key  = *key.value,
    .links            = *links.value,
    .transfers        = *transfers.value,
  });
}

R returned(const WithdrawalReturned& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto key          = paymentKey(request.transaction_id(), extras, "withdrawal_returned");
  const auto links        = paymentLinks(request, extras);
  const auto transfers    = lines({
    part(pending(request.player_id(), money), available(request.player_id(), money), request.funds().amount().value()),
  });
  if (!key.value || !links.value || !transfers.value)
  {
    return R::fail(firstError(key, links, transfers));
  }
  return spec({
    .template_id      = JournalTemplate::WithdrawalReturned,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = *key.value,
    .links            = *links.value,
    .transfers        = *transfers.value,
  });
}

R withheld(const WithdrawalWithheld& request, const std::optional<WithdrawalExtras>& extras) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto key          = paymentKey(request.transaction_id(), extras, "withdrawal_withheld");
  const auto links        = paymentLinks(request, extras);
  const auto transfers    = lines({
    part(pending(request.player_id(), money),
         playerAccount(AccountType::PlayerWithheld, request.player_id(), money, request.transaction_id().value()),
         request.funds().amount().value()),
  });
  if (!key.value || !links.value || !transfers.value)
  {
    return R::fail(firstError(key, links, transfers));
  }
  return spec({
    .template_id      = JournalTemplate::WithdrawalWithheld,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = *key.value,
    .links            = *links.value,
    .transfers        = *transfers.value,
  });
}

} // namespace withdrawal

namespace debt
{

R writtenOff(const DebtWrittenOff& request) noexcept
{
  const auto debt    = debtAccount(request.player_id(), request.money_config());
  const auto expense = houseAccount(AccountType::HouseBadDebtExpense, request.money_config());
  if (!debt.value || !expense.value)
  {
    return R::fail(firstError(debt, expense));
  }
  return spec(
    {
      .template_id      = JournalTemplate::DebtWrittenOff,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::DebtWrittenOff,
      .idempotency_key  = request.idempotency_key(),
      .actor            = request.actor(),
      .comment          = request.comment(),
      .reads            = {*debt.value, *expense.value},
      .planner_input    = std::to_string(request.player_id().value()),
    },
    [debt = *debt.value, expense = *expense.value](const BalanceView& v) noexcept
    {
      const Amount owed = debtOf(v, debt);
      return owed == 0 ? rejected("no debt to write off") : moves({transferIfAny(expense, debt, owed)});
    });
}

} // namespace debt

namespace funds
{

R confiscated(const FundsConfiscated& request) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto from         = [&request, &money]() noexcept -> Result<Account>
  {
    switch (request.from())
    {
      case ledger_api::ConfiscatedFrom::Available:
        return available(request.player_id(), money);
      case ledger_api::ConfiscatedFrom::PendingWithdrawal:
        return pending(request.player_id(), money);
      case ledger_api::ConfiscatedFrom::Withheld:
        if (request.transaction_id())
        {
          return playerAccount(AccountType::PlayerWithheld, request.player_id(), money, request.transaction_id()->value());
        }
        break;
      default:
        break;
    }
    return Result<Account>::fail("a withheld confiscation names the withdrawal's transaction");
  }();
  const auto confiscation = transfer(from, houseAccount(AccountType::HouseConfiscation, money), request.funds().amount().value());
  if (!confiscation.value)
  {
    return R::fail(confiscation.error);
  }
  return spec({
    .template_id      = JournalTemplate::FundsConfiscated,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::FundsConfiscated,
    .idempotency_key  = request.idempotency_key(),
    .actor            = request.actor(),
    .comment          = request.comment(),
    .transfers        = {*confiscation.value},
  });
}

} // namespace funds

} // namespace ledger::templates
