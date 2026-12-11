#include "ledger/templates/other.h"

#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"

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

R boughtIn(const Meta& meta, const BuyInArgs& a) noexcept
{
  if (a.fee.unit != a.buyIn.unit)
  {
    return R::fail(notOneUnit());
  }
  const Unit unit        = a.buyIn.unit;
  const AccountKey avail = available(a.player, unit);
  const AccountKey p     = pool(unit, a.tournamentId);
  const AccountKey fee   = feeIncome(unit);
  const auto chips       = positive({move(issuer(a.chips.unit, a.tournamentId), chipsInPlay(a.player, a.chips.unit, a.session), a.chips.amount)});
  const auto key         = orDefault(a.idempotencyKey, "tournament:" + a.tournamentId + ":buy_in:" + std::to_string(a.player));
  if (!a.entryId)
  {
    // Moving nothing at all is Invalid (the engine says so).
    const auto money = positive({move(avail, p, a.buyIn.amount), move(avail, fee, a.fee.amount)});
    auto transfers   = chips;
    transfers.insert(transfers.end(), money.begin(), money.end());
    return R::of(spec(JournalTemplate::TournamentBoughtIn,
                      meta,
                      {
                        .idempotencyKey = key,
                        .links          = {competition(a.tournamentId)},
                        .transfers      = transfers,
                      }));
  }
  // From the waitlist entry: it pays the buy-in, then the fee; available covers what it lacks and
  // gets what it holds beyond them. The entry closes.
  const AccountKey entry   = playerKey(AccountType::PlayerInWaitlist, a.player, unit, *a.entryId);
  const Amount buyInAmount = a.buyIn.amount;
  const Amount feeAmount   = a.fee.amount;
  return R::of(spec(JournalTemplate::TournamentBoughtIn,
                    meta,
                    {
                      .idempotencyKey = key,
                      .links          = {competition(a.tournamentId)},
                      .transfers      = chips,
                      .reads          = {entry, avail, p, fee},
                      .planner =
                        [buyInAmount, feeAmount, entry, avail, p, fee](const BalanceView& v)
                      {
                        if (!v.isOpen(entry))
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

JournalEntrySpec cashedOut(const Meta& meta, OwnerId player, Unit chipUnit, const std::string& t, const std::string& session, std::string key) noexcept
{
  return spec(JournalTemplate::TournamentCashedOut,
              meta,
              burnAll(
                {
                  .idempotencyKey = std::move(key),
                  .links          = {competition(t)},
                },
                chipsInPlay(player, chipUnit, session),
                issuer(chipUnit, t)));
}

R refunded(const Meta& meta, const RefundArgs& a) noexcept
{
  if (a.fee.unit != a.buyIn.unit)
  {
    return R::fail(notOneUnit());
  }
  const Unit unit = a.buyIn.unit;
  return R::of(spec(JournalTemplate::TournamentRefunded,
                    meta,
                    burnAll(
                      {
                        .idempotencyKey = orDefault(a.idempotencyKey, "tournament:" + a.tournamentId + ":refund:" + std::to_string(a.player)),
                        .links          = {competition(a.tournamentId)},
                        .transfers      = positive({move(pool(unit, a.tournamentId), available(a.player, unit), a.buyIn.amount),
                                                    move(feeIncome(unit), available(a.player, unit), a.fee.amount)}),
                      },
                      chipsInPlay(a.player, a.chipUnit, a.session),
                      issuer(a.chipUnit, a.tournamentId))));
}

JournalEntrySpec prizeAwarded(const Meta& meta, const PrizeArgs& a) noexcept
{
  const AccountKey p       = pool(a.funds.unit, a.tournamentId);
  const AccountKey overlay = houseKey(AccountType::HouseOverlayExpense, a.funds.unit);
  const AccountKey winner  = available(a.player, a.funds.unit);
  return spec(JournalTemplate::TournamentPrizeAwarded,
              meta,
              {
                .idempotencyKey = "tournament:" + a.tournamentId + ":prize:" + a.place,
                .links          = {competition(a.tournamentId)},
                .reads          = {p, overlay, winner},
                // The overlay first: the pool never goes below zero, not even inside the entry.
                .planner =
                  [p, overlay, winner, amount = a.funds.amount](const BalanceView& v)
                {
                  return Plan{.transfers = {move(overlay, p, std::max<Amount>(0, amount - v.balance(p))), move(p, winner, amount)}};
                },
                .plannerInput = std::to_string(a.player) + ";" + std::to_string(a.funds.amount),
              });
}

JournalEntrySpec closed(const Meta& meta, Unit unit, Unit chipUnit, const std::string& t) noexcept
{
  const AccountKey p   = pool(unit, t);
  const AccountKey fee = feeIncome(unit);
  const AccountKey iss = issuer(chipUnit, t);
  return spec(JournalTemplate::TournamentClosed,
              meta,
              {
                .idempotencyKey = "tournament:" + t + ":close",
                .links          = {competition(t)},
                .reads          = {p, fee, iss},
                // Already closed: nothing to do.
                .planner =
                  [p, fee](const BalanceView& v)
                {
                  return v.isOpen(p) ? Plan{.transfers = {move(p, fee, v.balance(p))}} : Plan{};
                },
                .plannerInput = "close",
                .closeAfter   = {p, iss},
              });
}

} // namespace tournament

namespace promo
{

JournalEntrySpec
credited(const Meta& meta, OwnerId player, const std::string& campaign, const Funds& funds, std::string key, const std::optional<std::string>& tableId) noexcept
{
  const Unit unit = funds.unit;
  const Link campaignLink{
    .type = LinkType::Campaign,
    .ref  = campaign,
  };
  return spec(JournalTemplate::PromoCredited,
              meta,
              {
                .idempotencyKey = std::move(key),
                .links          = tableId ? std::vector<Link>{campaignLink,
                                                              Link{
                                                                .type = LinkType::GameSession,
                                                                .ref  = *tableId,
                                                     }}
                                          : std::vector<Link>{campaignLink},
                .transfers      = {move(houseKey(AccountType::HouseBonusExpense, unit, campaign),
                                   tableId ? playerKey(AccountType::PlayerInPlay, player, unit, *tableId) : available(player, unit),
                                   funds.amount)},
              });
}

} // namespace promo

namespace compensation
{

JournalEntrySpec paid(const Meta& meta, OwnerId player, const Funds& funds, std::string key) noexcept
{
  return spec(JournalTemplate::CompensationPaid,
              meta,
              {
                .idempotencyKey = std::move(key),
                .transfers      = {move(houseKey(AccountType::HouseCompensationExpense, funds.unit), available(player, funds.unit), funds.amount)},
              });
}

} // namespace compensation

namespace payroll
{

R paid(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string key) noexcept
{
  return signedEntry(JournalTemplate::PayrollPaid, meta, AccountType::HousePayrollExpense, player, signedFunds, std::move(key));
}

} // namespace payroll

namespace p2p
{

JournalEntrySpec transferred(const Meta& meta, OwnerId sender, OwnerId receiver, const Funds& funds, std::string key) noexcept
{
  return spec(JournalTemplate::P2pTransferred,
              meta,
              {
                .idempotencyKey = std::move(key),
                .transfers      = {move(available(sender, funds.unit), available(receiver, funds.unit), funds.amount)},
              });
}

} // namespace p2p

namespace managed
{

JournalEntrySpec toppedUp(const Meta& meta, OwnerId player, const Funds& funds, std::string key) noexcept
{
  return spec(JournalTemplate::ManagedToppedUp,
              meta,
              {
                .idempotencyKey = std::move(key),
                .transfers      = {move(houseKey(AccountType::HouseManagedFloat, funds.unit), available(player, funds.unit), funds.amount)},
              });
}

JournalEntrySpec flushed(const Meta& meta, OwnerId player, Unit unit, std::string key) noexcept
{
  const AccountKey avail = available(player, unit);
  const AccountKey flt   = houseKey(AccountType::HouseManagedFloat, unit);
  return spec(JournalTemplate::ManagedFlushed,
              meta,
              {
                .idempotencyKey = std::move(key),
                .reads          = {avail, flt},
                .planner =
                  [avail, flt](const BalanceView& v)
                {
                  return Plan{.transfers = {move(avail, flt, v.balance(avail))}};
                },
                .plannerInput = "flush",
              });
}

} // namespace managed

namespace balance
{

R adjusted(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string key) noexcept
{
  return signedEntry(JournalTemplate::BalanceAdjusted, meta, AccountType::HouseManualAdjustment, player, signedFunds, std::move(key));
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

R converted(const Meta& meta, const ConvertArgs& a) noexcept
{
  if (a.from.unit == a.to.unit)
  {
    return R::fail("a conversion needs two different units");
  }
  return R::of(spec(JournalTemplate::CurrencyConverted,
                    meta,
                    {
                      .idempotencyKey = a.idempotencyKey,
                      .transfers      = {move(available(a.player, a.from.unit), houseKey(AccountType::HouseFxPosition, a.from.unit), a.from.amount),
                                         move(houseKey(AccountType::HouseFxPosition, a.to.unit), available(a.player, a.to.unit), a.to.amount)},
                    }));
}

} // namespace currency

} // namespace ledger::templates
