#include "ledger/templates/other.h"

#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"
#include "ledger/templates/requests.h"

#include <algorithm>

namespace ledger::templates
{

using namespace chart;

namespace
{

using R = Result<JournalEntrySpec>;

AccountKey available(OwnerId p, Unit u) noexcept
{
  return playerKey(AccountType::PlayerAvailable, p, u);
}

AccountKey pool(Unit u, const std::string& t) noexcept
{
  return houseKey(AccountType::TournamentPool, u, t);
}

AccountKey feeIncome(Unit u) noexcept
{
  return houseKey(AccountType::HouseFeeIncome, u, "0");
}

AccountKey issuer(Unit chips, const std::string& t) noexcept
{
  return houseKey(AccountType::TournamentChipIssuer, chips, t);
}

AccountKey chipsInPlay(OwnerId p, Unit chips, const std::string& session) noexcept
{
  return playerKey(AccountType::PlayerInPlay, p, chips, session);
}

std::string orDefault(const std::string& key, std::string fallback) noexcept
{
  return key.empty() ? std::move(fallback) : key;
}

TransferSpec move(const AccountKey& from, const AccountKey& to, Amount amount) noexcept
{
  return TransferSpec{
    .from     = from,
    .to       = to,
    .amount   = amount,
    .groupRef = std::nullopt,
  };
}

Link competition(const std::string& t) noexcept
{
  return Link{
    .type = LinkType::Competition,
    .ref  = t,
  };
}

// The transfers that move something (amount > 0): optional parts of a fixed entry.
std::vector<TransferSpec> positive(std::initializer_list<TransferSpec> transfers) noexcept
{
  std::vector<TransferSpec> out;
  std::copy_if(transfers.begin(),
               transfers.end(),
               std::back_inserter(out),
               [](const TransferSpec& t)
               {
                 return t.amount > 0;
               });
  return out;
}

// `body` that burns every chip of `held` (planner), closing it; nothing when it holds none.
JournalEntrySpec burnAll(JournalEntrySpec body, const AccountKey& held, const AccountKey& iss) noexcept
{
  body.reads.push_back(held);
  body.reads.push_back(iss);
  body.plannerInput += "burn:" + held.toString();
  body.planner = [held, iss](const BalanceView& v)
  {
    const Amount chips = v.balance(held);
    return chips > 0 ? Plan{ .transfers = { move(held, iss, chips) }, .closeAfter = { held }, } : Plan{};
  };
  return body;
}

// A signed amount between a house account and the player's available money; nullopt for 0 and
// for INT64_MIN, which has no positive counterpart to move.
std::optional<TransferSpec> signedTransfer(const AccountKey& house, const AccountKey& player, Amount signedAmount) noexcept
{
  const auto taken = checked::neg(signedAmount);
  if (signedAmount == 0 || !taken)
  {
    return std::nullopt;
  }
  return signedAmount > 0 ? move(house, player, signedAmount) : move(player, house, *taken);
}

R signedEntry(JournalTemplate id, const Meta& meta, AccountType houseType, OwnerId player, const Funds& signedFunds, std::string key) noexcept
{
  const auto transfer = signedTransfer(houseKey(houseType, signedFunds.unit), available(player, signedFunds.unit), signedFunds.amount);
  if (!transfer)
  {
    return R::fail("amount must not be 0 (nor the lowest int64, which has no positive counterpart)");
  }
  return R::of(spec(id,
                    meta,
                    {
                      .idempotencyKey = std::move(key),
                      .transfers      = {*transfer},
                    }));
}

std::string notOneUnit() noexcept
{
  return "the amounts must be in one money type and currency";
}

} // namespace

namespace tournament
{

R boughtIn(const Meta& meta, const TournamentBoughtIn& request) noexcept
{
  const auto buyInFunds = fundsOf(request.buy_in());
  const auto feeFunds   = fundsOf(request.fee());
  const auto chipFunds  = fundsOf(request.chips());
  if (!buyInFunds || !feeFunds || !chipFunds)
  {
    return R::fail("buy_in, fee and chips are required");
  }
  if (feeFunds->unit != buyInFunds->unit)
  {
    return R::fail(notOneUnit());
  }
  const OwnerId player                     = request.player_id().value();
  const std::string tournamentId           = request.tournament_id().value();
  const std::optional<std::string> entryId = textOf(request.waitlist_entry_id());
  const Unit unit                          = buyInFunds->unit;
  const AccountKey avail                   = available(player, unit);
  const AccountKey p                       = pool(unit, tournamentId);
  const AccountKey fee                     = feeIncome(unit);
  const AccountKey seat                    = chipsInPlay(player, chipFunds->unit, request.session_id().value());
  const auto chips                         = positive({move(issuer(chipFunds->unit, tournamentId), seat, chipFunds->amount)});
  const auto key                           = orDefault(request.idempotency_key().value(), "tournament:" + tournamentId + ":buy_in:" + std::to_string(player));
  if (!entryId)
  {
    // Moving nothing at all is Invalid (the engine says so).
    const auto money = positive({move(avail, p, buyInFunds->amount), move(avail, fee, feeFunds->amount)});
    auto transfers   = chips;
    transfers.insert(transfers.end(), money.begin(), money.end());
    return R::of(spec(JournalTemplate::TournamentBoughtIn,
                      meta,
                      {
                        .idempotencyKey = key,
                        .links          = {competition(tournamentId)},
                        .transfers      = transfers,
                      }));
  }
  // From the waitlist entry: it pays the buy-in, then the fee; available covers what it lacks and
  // gets what it holds beyond them. The entry closes.
  const AccountKey entry   = playerKey(AccountType::PlayerInWaitlist, player, unit, *entryId);
  const Amount buyInAmount = buyInFunds->amount;
  const Amount feeAmount   = feeFunds->amount;
  return R::of(spec(JournalTemplate::TournamentBoughtIn,
                    meta,
                    {
                      .idempotencyKey = key,
                      .links          = {competition(tournamentId)},
                      .transfers      = chips,
                      .reads          = {entry, avail, p, fee},
                      .planner =
                        [buyInAmount, feeAmount, entry, avail, p, fee](const BalanceView& v)
                      {
                        if (v.status(entry) != AccountStatus::Open)
                        {
                          return Plan::rejected("waitlist entry: already closed");
                        }
                        const Amount held           = v.balance(entry);
                        const Amount buyInFromEntry = std::min(held, buyInAmount);
                        const Amount feeFromEntry   = std::min(held - buyInFromEntry, feeAmount);
                        return Plan{.transfers = {move(entry, p, buyInFromEntry),
                                                  move(entry, fee, feeFromEntry),
                                                  move(entry, avail, held - buyInFromEntry - feeFromEntry),
                                                  move(avail, p, buyInAmount - buyInFromEntry),
                                                  move(avail, fee, feeAmount - feeFromEntry)}};
                      },
                      .plannerInput = std::to_string(buyInAmount) + ";" + std::to_string(feeAmount),
                      .closeAfter   = {entry},
                    }));
}

R cashedOut(const Meta& meta, const TournamentCashedOut& request) noexcept
{
  const auto chipUnit = unitOf(request.money_config());
  if (!chipUnit)
  {
    return R::fail("money_config is missing");
  }
  const std::string t = request.tournament_id().value();
  return R::of(spec(JournalTemplate::TournamentCashedOut,
                    meta,
                    burnAll(
                      {
                        .idempotencyKey = request.idempotency_key().value(),
                        .links          = {competition(t)},
                      },
                      chipsInPlay(request.player_id().value(), *chipUnit, request.session_id().value()),
                      issuer(*chipUnit, t))));
}

R refunded(const Meta& meta, const TournamentRefunded& request) noexcept
{
  const auto buyIn    = fundsOf(request.buy_in());
  const auto fee      = fundsOf(request.fee());
  const auto chipUnit = unitOf(request.chip_config());
  if (!buyIn || !fee || !chipUnit)
  {
    return R::fail("buy_in, fee and chip_config are required");
  }
  if (fee->unit != buyIn->unit)
  {
    return R::fail(notOneUnit());
  }
  const OwnerId player           = request.player_id().value();
  const std::string tournamentId = request.tournament_id().value();
  const Unit unit                = buyIn->unit;
  return R::of(spec(JournalTemplate::TournamentRefunded,
                    meta,
                    burnAll(
                      {
                        .idempotencyKey = orDefault(request.idempotency_key().value(), "tournament:" + tournamentId + ":refund:" + std::to_string(player)),
                        .links          = {competition(tournamentId)},
                        .transfers      = positive({move(pool(unit, tournamentId), available(player, unit), buyIn->amount),
                                                    move(feeIncome(unit), available(player, unit), fee->amount)}),
                      },
                      chipsInPlay(player, *chipUnit, request.session_id().value()),
                      issuer(*chipUnit, tournamentId))));
}

R prizeAwarded(const Meta& meta, const TournamentPrizeAwarded& request) noexcept
{
  const auto funds = fundsOf(request.funds());
  if (!funds)
  {
    return R::fail("funds is missing");
  }
  const OwnerId player           = request.player_id().value();
  const std::string tournamentId = request.tournament_id().value();
  const AccountKey p             = pool(funds->unit, tournamentId);
  const AccountKey overlay       = houseKey(AccountType::HouseOverlayExpense, funds->unit);
  const AccountKey winner        = available(player, funds->unit);
  return R::of(spec(JournalTemplate::TournamentPrizeAwarded,
                    meta,
                    {
                      .idempotencyKey = "tournament:" + tournamentId + ":prize:" + request.prize_id().value(),
                      .links          = {competition(tournamentId)},
                      .reads          = {p, overlay, winner},
                      // The overlay first: the pool never goes below zero, not even inside the entry.
                      .planner =
                        [p, overlay, winner, amount = funds->amount](const BalanceView& v)
                      {
                        return Plan{.transfers = {move(overlay, p, std::max<Amount>(0, amount - v.balance(p))), move(p, winner, amount)}};
                      },
                      .plannerInput = std::to_string(player) + ";" + std::to_string(funds->amount),
                    }));
}

R closed(const Meta& meta, const TournamentClosed& request) noexcept
{
  const auto unit     = unitOf(request.money_config());
  const auto chipUnit = unitOf(request.chip_config());
  if (!unit || !chipUnit)
  {
    return R::fail("money_config and chip_config are required");
  }
  const std::string t  = request.tournament_id().value();
  const AccountKey p   = pool(*unit, t);
  const AccountKey fee = feeIncome(*unit);
  const AccountKey iss = issuer(*chipUnit, t);
  return R::of(spec(JournalTemplate::TournamentClosed,
                    meta,
                    {
                      .idempotencyKey = "tournament:" + t + ":close",
                      .links          = {competition(t)},
                      .reads          = {p, fee, iss},
                      // Already closed: nothing to do.
                      .planner =
                        [p, fee](const BalanceView& v)
                      {
                        return v.status(p) == AccountStatus::Open ? Plan{.transfers = {move(p, fee, v.balance(p))}} : Plan{};
                      },
                      .plannerInput = "close",
                      .closeAfter   = {p, iss},
                    }));
}

} // namespace tournament

namespace promo
{

R credited(const Meta& meta, const PromoCredited& request) noexcept
{
  const auto funds = fundsOf(request.funds());
  if (!funds)
  {
    return R::fail("funds is missing");
  }
  const OwnerId player                     = request.player_id().value();
  const std::string campaign               = request.campaign_id().value();
  const std::optional<std::string> tableId = textOf(request.table_id());
  const Unit unit                          = funds->unit;
  const Link campaignLink{
    .type = LinkType::Campaign,
    .ref  = campaign,
  };
  return R::of(spec(JournalTemplate::PromoCredited,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .links          = tableId ? std::vector<Link>{campaignLink,
                                                                    Link{
                                                                      .type = LinkType::GameSession,
                                                                      .ref  = *tableId,
                                                           }}
                                                : std::vector<Link>{campaignLink},
                      .transfers      = {move(houseKey(AccountType::HouseBonusExpense, unit, campaign),
                                         tableId ? playerKey(AccountType::PlayerInPlay, player, unit, *tableId) : available(player, unit),
                                         funds->amount)},
                    }));
}

} // namespace promo

namespace compensation
{

R paid(const Meta& meta, const CompensationPaid& request) noexcept
{
  const auto funds = fundsOf(request.funds());
  if (!funds)
  {
    return R::fail("funds is missing");
  }
  const AccountKey player = available(request.player_id().value(), funds->unit);
  return R::of(spec(JournalTemplate::CompensationPaid,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .transfers      = {move(houseKey(AccountType::HouseCompensationExpense, funds->unit), player, funds->amount)},
                    }));
}

} // namespace compensation

namespace payroll
{

R paid(const Meta& meta, const PayrollPaid& request) noexcept
{
  const auto signedFunds = fundsOf(request.funds());
  if (!signedFunds)
  {
    return R::fail("funds is missing");
  }
  return signedEntry(
    JournalTemplate::PayrollPaid, meta, AccountType::HousePayrollExpense, request.player_id().value(), *signedFunds, request.idempotency_key().value());
}

} // namespace payroll

namespace p2p
{

R transferred(const Meta& meta, const P2pTransferred& request) noexcept
{
  const auto funds = fundsOf(request.funds());
  if (!funds)
  {
    return R::fail("funds is missing");
  }
  const AccountKey sender   = available(request.from_player_id().value(), funds->unit);
  const AccountKey receiver = available(request.to_player_id().value(), funds->unit);
  return R::of(spec(JournalTemplate::P2pTransferred,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .transfers      = {move(sender, receiver, funds->amount)},
                    }));
}

} // namespace p2p

namespace managed
{

R toppedUp(const Meta& meta, const ManagedToppedUp& request) noexcept
{
  const auto funds = fundsOf(request.funds());
  if (!funds)
  {
    return R::fail("funds is missing");
  }
  const AccountKey player = available(request.player_id().value(), funds->unit);
  return R::of(spec(JournalTemplate::ManagedToppedUp,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .transfers      = {move(houseKey(AccountType::HouseManagedFloat, funds->unit), player, funds->amount)},
                    }));
}

R flushed(const Meta& meta, const ManagedFlushed& request) noexcept
{
  const auto unit = unitOf(request.money_config());
  if (!unit)
  {
    return R::fail("money_config is missing");
  }
  const AccountKey avail = available(request.player_id().value(), *unit);
  const AccountKey flt   = houseKey(AccountType::HouseManagedFloat, *unit);
  return R::of(spec(JournalTemplate::ManagedFlushed,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .reads          = {avail, flt},
                      .planner =
                        [avail, flt](const BalanceView& v)
                      {
                        return Plan{.transfers = {move(avail, flt, v.balance(avail))}};
                      },
                      .plannerInput = "flush",
                    }));
}

} // namespace managed

namespace balance
{

R adjusted(const Meta& meta, const BalanceAdjusted& request) noexcept
{
  const auto signedFunds = fundsOf(request.funds());
  if (!signedFunds)
  {
    return R::fail("funds is missing");
  }
  return signedEntry(
    JournalTemplate::BalanceAdjusted, meta, AccountType::HouseManualAdjustment, request.player_id().value(), *signedFunds, request.idempotency_key().value());
}

R opened(const Meta& meta, const BalanceOpened& request) noexcept
{
  const auto funds = fundsOf(request.funds());
  if (!funds)
  {
    return R::fail("funds is missing");
  }
  return opened(meta, playerKey(AccountType::PlayerAvailable, request.player_id().value(), funds->unit), *funds, request.idempotency_key().value());
}

R opened(const Meta& meta, const AccountKey& account, const Funds& funds) noexcept
{
  return opened(meta, account, funds, "opening:" + account.toString());
}

R opened(const Meta& meta, const AccountKey& account, const Funds& funds, std::string key) noexcept
{
  if (funds.unit != account.unit)
  {
    return R::fail("the opening balance must be in the account's money type and currency");
  }
  return R::of(spec(JournalTemplate::BalanceOpened,
                    meta,
                    {
                      .idempotencyKey = std::move(key),
                      .transfers      = {move(houseKey(AccountType::HouseOpeningBalance, account.unit), account, funds.amount)},
                    }));
}

} // namespace balance

namespace currency
{

R converted(const Meta& meta, const CurrencyConverted& request) noexcept
{
  const auto from = fundsOf(request.from());
  const auto to   = fundsOf(request.to());
  if (!from || !to)
  {
    return R::fail("from and to are required");
  }
  if (from->unit == to->unit)
  {
    return R::fail("a conversion needs two different units");
  }
  const OwnerId player = request.player_id().value();
  return R::of(spec(JournalTemplate::CurrencyConverted,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .transfers      = {move(available(player, from->unit), houseKey(AccountType::HouseFxPosition, from->unit), from->amount),
                                         move(houseKey(AccountType::HouseFxPosition, to->unit), available(player, to->unit), to->amount)},
                    }));
}

} // namespace currency

} // namespace ledger::templates
