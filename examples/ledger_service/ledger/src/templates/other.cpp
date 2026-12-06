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

AccountKey available(OwnerId p, Unit u)
{
  return playerKey(AccountType::PlayerAvailable, p, u);
}
AccountKey pool(Unit u, const std::string& t)
{
  return houseKey(AccountType::TournamentPool, u, t);
}
AccountKey feeIncome(Unit u)
{
  return houseKey(AccountType::HouseFeeIncome, u, "0");
}
AccountKey issuer(Unit chips, const std::string& t)
{
  return houseKey(AccountType::TournamentChipIssuer, chips, t);
}
AccountKey chipsInPlay(OwnerId p, Unit chips, const std::string& session)
{
  return playerKey(AccountType::PlayerInPlay, p, chips, session);
}
std::string orDefault(const std::string& key, std::string fallback)
{
  return key.empty() ? std::move(fallback) : key;
}

TransferSpec move(const AccountKey& from, const AccountKey& to, Amount amount)
{
  return TransferSpec{
    .from     = from,
    .to       = to,
    .amount   = amount,
    .groupRef = std::nullopt,
  };
}

Link competition(const std::string& t)
{
  return Link{
    .type = LinkType::Competition,
    .ref  = t,
  };
}

// The transfers that move something (amount > 0): optional parts of a fixed entry.
std::vector<TransferSpec> positive(std::initializer_list<TransferSpec> transfers)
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
JournalEntrySpec burnAll(JournalEntrySpec body, const AccountKey& held, const AccountKey& iss)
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
std::optional<TransferSpec> signedTransfer(const AccountKey& house, const AccountKey& player, Amount signedAmount)
{
  const auto taken = checked::neg(signedAmount);
  if (signedAmount == 0 || !taken)
  {
    return std::nullopt;
  }
  return signedAmount > 0 ? move(house, player, signedAmount) : move(player, house, *taken);
}

R signedEntry(JournalTemplate id, const Meta& meta, AccountType houseType, OwnerId player, const Funds& signedFunds, std::string key)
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

std::string notOneUnit()
{
  return "the amounts must be in one money type and currency";
}

} // namespace

namespace tournaments
{

R registerPlayer(const Meta& meta, OwnerId player, const std::string& t, const Funds& buyIn, const Funds& fee)
{
  if (fee.unit != buyIn.unit)
  {
    return R::fail(notOneUnit());
  }
  const Unit unit = buyIn.unit;
  return R::of(
    spec(JournalTemplate::TournamentRegister,
         meta,
         {
           .idempotencyKey = "tournament:" + t + ":register:" + std::to_string(player),
           .links          = {competition(t)},
           .transfers      = positive({move(available(player, unit), pool(unit, t), buyIn.amount), move(available(player, unit), feeIncome(unit), fee.amount)}),
         }));
}

R unregisterPlayer(const Meta& meta, OwnerId player, const std::string& t, const Funds& buyIn, const Funds& fee)
{
  if (fee.unit != buyIn.unit)
  {
    return R::fail(notOneUnit());
  }
  const Unit unit = buyIn.unit;
  return R::of(
    spec(JournalTemplate::TournamentUnregister,
         meta,
         {
           .idempotencyKey = "tournament:" + t + ":unregister:" + std::to_string(player),
           .links          = {competition(t)},
           .transfers      = positive({move(pool(unit, t), available(player, unit), buyIn.amount), move(feeIncome(unit), available(player, unit), fee.amount)}),
         }));
}

JournalEntrySpec overlay(const Meta& meta, const std::string& t, const Funds& funds)
{
  return spec(JournalTemplate::TournamentOverlay,
              meta,
              {
                .idempotencyKey = "tournament:" + t + ":overlay",
                .links          = {competition(t)},
                .transfers      = {move(houseKey(AccountType::HouseOverlayExpense, funds.unit), pool(funds.unit, t), funds.amount)},
              });
}

JournalEntrySpec awardPrize(const Meta& meta, OwnerId player, const std::string& t, const Funds& funds, bool lastPrize)
{
  return spec(JournalTemplate::TournamentPrize,
              meta,
              {
                .idempotencyKey = "tournament:" + t + ":prize:" + std::to_string(player),
                .links          = {competition(t)},
                .transfers      = {move(pool(funds.unit, t), available(player, funds.unit), funds.amount)},
                .closeAfter     = lastPrize ? std::vector<AccountKey>{pool(funds.unit, t)} : std::vector<AccountKey>{},
              });
}

R buyIn(const Meta& meta, const BuyInArgs& a)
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
    return R::of(spec(JournalTemplate::TournamentBuyIn,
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
  return R::of(spec(JournalTemplate::TournamentBuyIn,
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

R chips(const Meta& meta, OwnerId player, const std::string& t, const std::string& session, const Funds& chips, std::string key)
{
  const Amount signedChips = chips.amount;
  const auto taken         = checked::neg(signedChips);
  if (signedChips == 0 || !taken)
  {
    return R::fail("chips must not be 0 (nor the lowest int64, which has no positive counterpart)");
  }
  const AccountKey iss  = issuer(chips.unit, t);
  const AccountKey held = chipsInPlay(player, chips.unit, session);
  return R::of(spec(JournalTemplate::TournamentChips,
                    meta,
                    {
                      .idempotencyKey = std::move(key),
                      .links          = {competition(t)},
                      .transfers      = {signedChips > 0 ? move(iss, held, signedChips) : move(held, iss, *taken)},
                    }));
}

JournalEntrySpec burnChips(const Meta& meta, OwnerId player, Unit chipUnit, const std::string& t, const std::string& session, std::string key)
{
  return spec(JournalTemplate::TournamentChips,
              meta,
              burnAll(
                {
                  .idempotencyKey = std::move(key),
                  .links          = {competition(t)},
                },
                chipsInPlay(player, chipUnit, session),
                issuer(chipUnit, t)));
}

R refund(const Meta& meta, const RefundArgs& a)
{
  if (a.fee.unit != a.buyIn.unit)
  {
    return R::fail(notOneUnit());
  }
  const Unit unit = a.buyIn.unit;
  return R::of(spec(JournalTemplate::TournamentUnregister,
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

JournalEntrySpec prize(const Meta& meta, const PrizeArgs& a)
{
  const AccountKey p       = pool(a.funds.unit, a.tournamentId);
  const AccountKey overlay = houseKey(AccountType::HouseOverlayExpense, a.funds.unit);
  const AccountKey winner  = available(a.player, a.funds.unit);
  return spec(JournalTemplate::TournamentPrize,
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

JournalEntrySpec close(const Meta& meta, Unit unit, Unit chipUnit, const std::string& t)
{
  const AccountKey p   = pool(unit, t);
  const AccountKey fee = feeIncome(unit);
  const AccountKey iss = issuer(chipUnit, t);
  return spec(JournalTemplate::TournamentClose,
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

} // namespace tournaments

namespace promo
{

JournalEntrySpec
credit(const Meta& meta, OwnerId player, const std::string& campaign, const Funds& funds, std::string key, const std::optional<std::string>& tableId)
{
  const Unit unit = funds.unit;
  const Link campaignLink{
    .type = LinkType::Campaign,
    .ref  = campaign,
  };
  return spec(JournalTemplate::PromoCredit,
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

JournalEntrySpec compensation(const Meta& meta, OwnerId player, const Funds& funds, std::string key)
{
  return spec(JournalTemplate::Compensation,
              meta,
              {
                .idempotencyKey = std::move(key),
                .transfers      = {move(houseKey(AccountType::HouseCompensationExpense, funds.unit), available(player, funds.unit), funds.amount)},
              });
}

R payroll(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string key)
{
  return signedEntry(JournalTemplate::Payroll, meta, AccountType::HousePayrollExpense, player, signedFunds, std::move(key));
}

JournalEntrySpec p2pTransfer(const Meta& meta, OwnerId sender, OwnerId receiver, const Funds& funds, std::string key)
{
  return spec(JournalTemplate::P2pTransfer,
              meta,
              {
                .idempotencyKey = std::move(key),
                .transfers      = {move(available(sender, funds.unit), available(receiver, funds.unit), funds.amount)},
              });
}

R managedFloat(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string key)
{
  return signedEntry(JournalTemplate::ManagedFloat, meta, AccountType::HouseManagedFloat, player, signedFunds, std::move(key));
}

JournalEntrySpec managedFlush(const Meta& meta, OwnerId player, Unit unit, std::string key)
{
  const AccountKey avail = available(player, unit);
  const AccountKey flt   = houseKey(AccountType::HouseManagedFloat, unit);
  return spec(JournalTemplate::ManagedFloat,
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

} // namespace promo

namespace ops
{

R manualAdjustment(const Meta& meta, OwnerId player, const Funds& signedFunds, std::string key)
{
  return signedEntry(JournalTemplate::ManualAdjustment, meta, AccountType::ManualAdjustment, player, signedFunds, std::move(key));
}

R openingBalance(const Meta& meta, const AccountKey& account, const Funds& funds)
{
  return openingBalance(meta, account, funds, "opening:" + account.toString());
}

R openingBalance(const Meta& meta, const AccountKey& account, const Funds& funds, std::string key)
{
  if (funds.unit != account.unit)
  {
    return R::fail("the opening balance must be in the account's money type and currency");
  }
  return R::of(spec(JournalTemplate::OpeningBalance,
                    meta,
                    {
                      .idempotencyKey = std::move(key),
                      .transfers      = {move(houseKey(AccountType::MigrationOpening, account.unit), account, funds.amount)},
                    }));
}

} // namespace ops

namespace fx
{

R convert(const Meta& meta, const ConvertArgs& a)
{
  if (a.from.unit == a.to.unit)
  {
    return R::fail("a conversion needs two different units");
  }
  return R::of(spec(JournalTemplate::FxConversion,
                    meta,
                    {
                      .idempotencyKey = a.idempotencyKey,
                      .transfers      = {move(available(a.player, a.from.unit), houseKey(AccountType::FxPosition, a.from.unit), a.from.amount),
                                         move(houseKey(AccountType::FxPosition, a.to.unit), available(a.player, a.to.unit), a.to.amount)},
                    }));
}

} // namespace fx

} // namespace ledger::templates
