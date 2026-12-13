#include "ledger/templates/other.h"

#include "generated/cpp/types/RefId.hpp"
#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <initializer_list>

namespace ledger::templates
{

using ledger_api::RefId;

namespace
{

using R    = Result<JournalEntrySpec>;
using Part = Result<std::optional<TransferLine>>;

Result<Account> available(const PlayerId& player, const MoneyConfig& money) noexcept
{
  return playerAccount(AccountType::PlayerAvailable, player, money);
}

Result<Account> pool(const MoneyConfig& money, const RefId& tournament) noexcept
{
  return houseAccount(AccountType::TournamentPool, money, tournament.value());
}

Result<Account> feeIncome(const MoneyConfig& money) noexcept
{
  return houseAccount(AccountType::HouseFeeIncome, money, "0");
}

Result<Account> issuer(const MoneyConfig& chips, const RefId& tournament) noexcept
{
  return houseAccount(AccountType::TournamentChipIssuer, chips, tournament.value());
}

Result<Account> chipsInPlay(const PlayerId& player, const MoneyConfig& chips, const RefId& session) noexcept
{
  return playerAccount(AccountType::PlayerInPlay, player, chips, session.value());
}

Result<JournalEntryLink> competition(const RefId& tournament) noexcept
{
  return link(LinkType::Competition, tournament.value());
}

// The error of the first result that has no value (the caller checked that one hasn't).
template<class... T>
std::string firstError(const Result<T>&... results) noexcept
{
  std::string error;
  ((error.empty() && !results.value ? static_cast<void>(error = results.error) : static_cast<void>(0)), ...);
  return error;
}

// A fixed transfer that may move nothing (a freeroll's buy-in, chips issued later): none for 0.
Part ifAny(const Result<Account>& from, const Result<Account>& to, const Amount amount) noexcept
{
  if (!from.value || !to.value)
  {
    return Part::fail(firstError(from, to));
  }
  return transferIfAny(*from.value, *to.value, amount);
}

// The transfers that move something, or the first error.
Result<std::vector<TransferLine>> present(std::initializer_list<Part> parts) noexcept
{
  std::vector<TransferLine> lines;
  lines.reserve(parts.size());
  for (const auto& part : parts)
  {
    if (!part.value)
    {
      return Result<std::vector<TransferLine>>::fail(part.error);
    }
    if (*part.value)
    {
      lines.push_back(**part.value);
    }
  }
  return Result<std::vector<TransferLine>>::of(std::move(lines));
}

// Burns every chip `held` holds back to the issuer under the lock and closes it; nothing when it
// holds none.
Planner burnAll(const Account& held, const Account& chipIssuer) noexcept
{
  return [held, chipIssuer](const BalanceView& view) noexcept
  {
    const Amount chips = view.balance(held);
    return chips > 0 ? moves({transferIfAny(held, chipIssuer, chips)}, {held}) : planned({});
  };
}

// A signed change between a house account and the player's available money: a positive amount
// from the house, a negative one back to it.
Result<TransferLine> signedTransfer(const AccountType houseType, const PlayerId& player, const FundsChange& funds) noexcept
{
  const MoneyConfig money = moneyOf(funds);
  const Amount amount     = funds.amount().value();
  const auto taken        = checked::neg(amount);
  if (amount == 0 || !taken)
  {
    return Result<TransferLine>::fail("amount must not be 0 (nor the lowest int64, which has no positive counterpart)");
  }
  const auto house  = houseAccount(houseType, money);
  const auto toward = available(player, money);
  return amount > 0 ? transfer(house, toward, amount) : transfer(toward, house, *taken);
}

std::string notOneMoneyConfig() noexcept
{
  return "the amounts must be in one money type and currency";
}

// The caller's rate as the entry's metadata: a JSON object of strings, {"rate":"…"}, quotes and
// backslashes escaped and control characters dropped (the form the journal has always kept).
std::string rateMetadata(const std::string& rate) noexcept
{
  std::string out = "{\"rate\":\"";
  for (const char ch : rate)
  {
    if (ch == '"' || ch == '\\')
    {
      out += '\\';
    }
    if (static_cast<std::uint8_t>(ch) >= 0x20)
    {
      out += ch;
    }
  }
  return out + "\"}";
}

} // namespace

namespace tournament
{

R boughtIn(const TournamentBoughtIn& request) noexcept
{
  const MoneyConfig money = moneyOf(request.buy_in());
  if (moneyOf(request.fee()) != money)
  {
    return R::fail(notOneMoneyConfig());
  }
  const MoneyConfig chipMoney = moneyOf(request.chips());
  const Amount buyIn          = request.buy_in().amount().value();
  const Amount fee            = request.fee().amount().value();
  const auto avail            = available(request.player_id(), money);
  const auto prizePool        = pool(money, request.tournament_id());
  const auto house            = feeIncome(money);
  const auto chips =
    ifAny(issuer(chipMoney, request.tournament_id()), chipsInPlay(request.player_id(), chipMoney, request.session_id()), request.chips().amount().value());
  const auto tournamentLink = competition(request.tournament_id());
  const auto& entryId       = request.waitlist_entry_id();
  if (!entryId)
  {
    // Moving nothing at all is Invalid (the engine says so).
    const auto transfers = present({chips, ifAny(avail, prizePool, buyIn), ifAny(avail, house, fee)});
    if (!transfers.value || !tournamentLink.value)
    {
      return R::fail(firstError(transfers, tournamentLink));
    }
    return spec({
      .template_id      = JournalTemplate::TournamentBoughtIn,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {*tournamentLink.value},
      .transfers        = *transfers.value,
    });
  }
  // From the waitlist entry: it pays the buy-in, then the fee; available covers what it lacks and
  // gets what it holds beyond them. The entry closes.
  const auto entry     = playerAccount(AccountType::PlayerInWaitlist, request.player_id(), money, entryId->value());
  const auto transfers = present({chips});
  if (!entry.value || !avail.value || !prizePool.value || !house.value || !transfers.value || !tournamentLink.value)
  {
    return R::fail(firstError(entry, avail, prizePool, house, transfers, tournamentLink));
  }
  return spec(
    {
      .template_id      = JournalTemplate::TournamentBoughtIn,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {*tournamentLink.value},
      .transfers        = *transfers.value,
      .reads            = {*entry.value, *avail.value, *prizePool.value, *house.value},
      .planner_input    = std::to_string(buyIn) + ";" + std::to_string(fee),
      .close_after      = {*entry.value},
    },
    [buyIn, fee, entry = *entry.value, avail = *avail.value, prizePool = *prizePool.value, house = *house.value](const BalanceView& view) noexcept
    {
      if (view.status(entry) != AccountStatus::Open)
      {
        return rejected("waitlist entry: already closed");
      }
      const Amount held = view.balance(entry);
      if (held < 0)
      {
        return rejected("waitlist entry: a negative balance");
      }
      const Amount buyInFromEntry = std::min(held, buyIn);
      const Amount feeFromEntry   = std::min(held - buyInFromEntry, fee);
      return moves({transferIfAny(entry, prizePool, buyInFromEntry),
                    transferIfAny(entry, house, feeFromEntry),
                    transferIfAny(entry, avail, held - buyInFromEntry - feeFromEntry),
                    transferIfAny(avail, prizePool, buyIn - buyInFromEntry),
                    transferIfAny(avail, house, fee - feeFromEntry)});
    });
}

R cashedOut(const TournamentCashedOut& request) noexcept
{
  const auto held           = chipsInPlay(request.player_id(), request.money_config(), request.session_id());
  const auto chipIssuer     = issuer(request.money_config(), request.tournament_id());
  const auto tournamentLink = competition(request.tournament_id());
  if (!held.value || !chipIssuer.value || !tournamentLink.value)
  {
    return R::fail(firstError(held, chipIssuer, tournamentLink));
  }
  return spec(
    {
      .template_id      = JournalTemplate::TournamentCashedOut,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::TournamentCashout,
      .idempotency_key  = request.idempotency_key(),
      .links            = {*tournamentLink.value},
      .reads            = {*held.value, *chipIssuer.value},
      .planner_input    = "burn:" + toText(*held.value),
    },
    burnAll(*held.value, *chipIssuer.value));
}

R refunded(const TournamentRefunded& request) noexcept
{
  const MoneyConfig money = moneyOf(request.buy_in());
  if (moneyOf(request.fee()) != money)
  {
    return R::fail(notOneMoneyConfig());
  }
  const auto avail     = available(request.player_id(), money);
  const auto transfers = present(
    {ifAny(pool(money, request.tournament_id()), avail, request.buy_in().amount().value()), ifAny(feeIncome(money), avail, request.fee().amount().value())});
  const auto held           = chipsInPlay(request.player_id(), request.chip_config(), request.session_id());
  const auto chipIssuer     = issuer(request.chip_config(), request.tournament_id());
  const auto tournamentLink = competition(request.tournament_id());
  if (!transfers.value || !held.value || !chipIssuer.value || !tournamentLink.value)
  {
    return R::fail(firstError(transfers, held, chipIssuer, tournamentLink));
  }
  return spec(
    {
      .template_id      = JournalTemplate::TournamentRefunded,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {*tournamentLink.value},
      .transfers        = *transfers.value,
      .reads            = {*held.value, *chipIssuer.value},
      .planner_input    = "burn:" + toText(*held.value),
    },
    burnAll(*held.value, *chipIssuer.value));
}

R prizeAwarded(const TournamentPrizeAwarded& request) noexcept
{
  const MoneyConfig money   = moneyOf(request.funds());
  const Amount amount       = request.funds().amount().value();
  const auto prizePool      = pool(money, request.tournament_id());
  const auto overlay        = houseAccount(AccountType::HouseOverlayExpense, money);
  const auto winner         = available(request.player_id(), money);
  const auto tournamentLink = competition(request.tournament_id());
  const auto key            = made(IdempotencyKey::create("tournament:" + request.tournament_id().value() + ":prize:" + request.prize_id().value()));
  if (!prizePool.value || !overlay.value || !winner.value || !tournamentLink.value || !key.value)
  {
    return R::fail(firstError(prizePool, overlay, winner, tournamentLink, key));
  }
  return spec(
    {
      .template_id      = JournalTemplate::TournamentPrizeAwarded,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::AwardTournamentPrizes,
      .idempotency_key  = *key.value,
      .links            = {*tournamentLink.value},
      .reads            = {*prizePool.value, *overlay.value, *winner.value},
      .planner_input    = std::to_string(request.player_id().value()) + ";" + std::to_string(amount),
    },
    // The overlay first: the pool never goes below zero, not even inside the entry.
    [amount, prizePool = *prizePool.value, overlay = *overlay.value, winner = *winner.value](const BalanceView& view) noexcept
    {
      const auto lacking = checked::sub(amount, view.balance(prizePool));
      if (!lacking)
      {
        return rejected("tournament pool: a balance out of range");
      }
      return moves({transferIfAny(overlay, prizePool, std::max<Amount>(0, *lacking)), transferIfAny(prizePool, winner, amount)});
    });
}

R closed(const TournamentClosed& request) noexcept
{
  const auto prizePool      = pool(request.money_config(), request.tournament_id());
  const auto house          = feeIncome(request.money_config());
  const auto chipIssuer     = issuer(request.chip_config(), request.tournament_id());
  const auto tournamentLink = competition(request.tournament_id());
  const auto key            = made(IdempotencyKey::create("tournament:" + request.tournament_id().value() + ":close"));
  if (!prizePool.value || !house.value || !chipIssuer.value || !tournamentLink.value || !key.value)
  {
    return R::fail(firstError(prizePool, house, chipIssuer, tournamentLink, key));
  }
  return spec(
    {
      .template_id      = JournalTemplate::TournamentClosed,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::TournamentClosed,
      .idempotency_key  = *key.value,
      .links            = {*tournamentLink.value},
      .reads            = {*prizePool.value, *house.value, *chipIssuer.value},
      .planner_input    = "close",
      .close_after      = {*prizePool.value, *chipIssuer.value},
    },
    // Already closed: nothing to do.
    [prizePool = *prizePool.value, house = *house.value](const BalanceView& view) noexcept
    {
      return view.status(prizePool) == AccountStatus::Open ? moves({transferIfAny(prizePool, house, view.balance(prizePool))}) : planned({});
    });
}

} // namespace tournament

namespace promo
{

R credited(const PromoCredited& request) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto& table       = request.table_id();
  const auto campaign     = link(LinkType::Campaign, request.campaign_id().value());
  const auto links        = table ? all({campaign, link(LinkType::GameSession, table->value())}) : all({campaign});
  const auto credit =
    transfer(houseAccount(AccountType::HouseBonusExpense, money, request.campaign_id().value()),
             table ? playerAccount(AccountType::PlayerInPlay, request.player_id(), money, table->value()) : available(request.player_id(), money),
             request.funds().amount().value());
  if (!links.value || !credit.value)
  {
    return R::fail(firstError(links, credit));
  }
  return spec({
    .template_id      = JournalTemplate::PromoCredited,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .links            = *links.value,
    .transfers        = {*credit.value},
  });
}

} // namespace promo

namespace compensation
{

R paid(const CompensationPaid& request) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto payment =
    transfer(houseAccount(AccountType::HouseCompensationExpense, money), available(request.player_id(), money), request.funds().amount().value());
  if (!payment.value)
  {
    return R::fail(payment.error);
  }
  return spec({
    .template_id      = JournalTemplate::CompensationPaid,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {*payment.value},
  });
}

} // namespace compensation

namespace payroll
{

R paid(const PayrollPaid& request) noexcept
{
  const auto payment = signedTransfer(AccountType::HousePayrollExpense, request.player_id(), request.funds());
  if (!payment.value)
  {
    return R::fail(payment.error);
  }
  return spec({
    .template_id      = JournalTemplate::PayrollPaid,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {*payment.value},
  });
}

} // namespace payroll

namespace p2p
{

R transferred(const P2pTransferred& request) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto payment      = transfer(available(request.from_player_id(), money), available(request.to_player_id(), money), request.funds().amount().value());
  if (!payment.value)
  {
    return R::fail(payment.error);
  }
  return spec({
    .template_id      = JournalTemplate::P2pTransferred,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::TransferMoneyP2P,
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {*payment.value},
  });
}

} // namespace p2p

namespace managed
{

R toppedUp(const ManagedToppedUp& request) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto topUp = transfer(houseAccount(AccountType::HouseManagedFloat, money), available(request.player_id(), money), request.funds().amount().value());
  if (!topUp.value)
  {
    return R::fail(topUp.error);
  }
  return spec({
    .template_id      = JournalTemplate::ManagedToppedUp,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::ManagedPlayerTopUp,
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {*topUp.value},
  });
}

R flushed(const ManagedFlushed& request) noexcept
{
  const auto avail      = available(request.player_id(), request.money_config());
  const auto houseFloat = houseAccount(AccountType::HouseManagedFloat, request.money_config());
  if (!avail.value || !houseFloat.value)
  {
    return R::fail(firstError(avail, houseFloat));
  }
  return spec(
    {
      .template_id      = JournalTemplate::ManagedFlushed,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::ManagedPlayerFlushBalance,
      .idempotency_key  = request.idempotency_key(),
      .reads            = {*avail.value, *houseFloat.value},
      .planner_input    = "flush",
    },
    [avail = *avail.value, houseFloat = *houseFloat.value](const BalanceView& view) noexcept
    {
      return moves({transferIfAny(avail, houseFloat, view.balance(avail))});
    });
}

} // namespace managed

namespace balance
{

R adjusted(const BalanceAdjusted& request) noexcept
{
  const auto adjustment = signedTransfer(AccountType::HouseManualAdjustment, request.player_id(), request.funds());
  if (!adjustment.value)
  {
    return R::fail(adjustment.error);
  }
  return spec({
    .template_id      = JournalTemplate::BalanceAdjusted,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .actor            = request.actor(),
    .comment          = request.comment(),
    .transfers        = {*adjustment.value},
  });
}

R opened(const BalanceOpened& request) noexcept
{
  const auto account = available(request.player_id(), moneyOf(request.funds()));
  if (!account.value)
  {
    return R::fail(account.error);
  }
  return opened(*account.value, request.funds().amount(), request.reason_id(), request.idempotency_key());
}

R opened(const Account& account, const PositiveCents& amount, const UpdateBalanceReason reason, const std::optional<IdempotencyKey>& key) noexcept
{
  const auto idempotencyKey = key ? Result<IdempotencyKey>::of(*key) : made(IdempotencyKey::create("opening:" + toText(account)));
  const auto opening        = transfer(houseAccount(AccountType::HouseOpeningBalance, moneyOf(account)), Result<Account>::of(account), amount.value());
  if (!idempotencyKey.value || !opening.value)
  {
    return R::fail(firstError(idempotencyKey, opening));
  }
  return spec({
    .template_id      = JournalTemplate::BalanceOpened,
    .template_version = chart::version1(),
    .reason_id        = reason,
    .idempotency_key  = *idempotencyKey.value,
    .transfers        = {*opening.value},
  });
}

} // namespace balance

namespace currency
{

R converted(const CurrencyConverted& request) noexcept
{
  const MoneyConfig from = moneyOf(request.from());
  const MoneyConfig to   = moneyOf(request.to());
  if (from == to)
  {
    return R::fail("a conversion needs two different units");
  }
  const auto halves = all({transfer(available(request.player_id(), from), houseAccount(AccountType::HouseFxPosition, from), request.from().amount().value()),
                           transfer(houseAccount(AccountType::HouseFxPosition, to), available(request.player_id(), to), request.to().amount().value())});
  if (!halves.value)
  {
    return R::fail(halves.error);
  }
  return spec({
    .template_id      = JournalTemplate::CurrencyConverted,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::CurrencyConverted,
    .idempotency_key  = request.idempotency_key(),
    .metadata         = rateMetadata(request.rate()),
    .transfers        = *halves.value,
  });
}

} // namespace currency

} // namespace ledger::templates
