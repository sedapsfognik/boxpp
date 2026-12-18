#include "logic/core/RequestHash.hpp"

#include <set>

#include <boxpp/Fnv1a.hpp>

namespace ledger
{

namespace
{

void addAccount(boxpp::Fnv1a& hash, const Account& account) noexcept
{
  hash.addNumber(ledger_api::toInt(account.typeId()));
  hash.addNumber(account.ownerId().value());
  hash.addNumber(ledger_api::toInt(account.moneyTypeId()));
  hash.addNumber(ledger_api::toInt(account.currencyId()));
  hash.addText(account.ref().value());
}

} // namespace

// The bytes it hashes, in this order, are those of the hashes already stored: keep them.
std::string requestHash(const JournalEntrySpec& spec, const ServiceName& service) noexcept
{
  boxpp::Fnv1a hash;
  hash.addNumber(ledger_api::toInt(spec.operationId()));
  hash.addNumber(spec.operationVersion().value());
  hash.addNumber(ledger_api::toInt(spec.reasonId()));
  hash.addText(service.value());
  hash.addNumber(spec.links().size());
  for (const JournalEntryLink& link : std::set<JournalEntryLink>(spec.links().begin(), spec.links().end()))
  {
    hash.addNumber(ledger_api::toInt(link.typeId()));
    hash.addText(link.ref().value());
  }

  hash.addNumber(spec.transfers().size());
  for (const TransferLine& transfer : spec.transfers())
  {
    addAccount(hash, transfer.from());
    addAccount(hash, transfer.to());
    hash.addNumber(static_cast<std::uint64_t>(transfer.amount().value()));
    hash.addOptionalText(transfer.groupRef() ? std::optional<std::string>(transfer.groupRef()->value()) : std::nullopt);
  }

  hash.addNumber(spec.reads().size());
  for (const Account& account : spec.reads())
  {
    addAccount(hash, account);
  }

  hash.addNumber(spec.actsOn().size());
  for (const JournalEntryId& actedOn : spec.actsOn())
  {
    hash.addNumber(actedOn.value());
  }

  hash.addNumber(spec.closeAfter().size());
  for (const Account& account : spec.closeAfter())
  {
    addAccount(hash, account);
  }

  hash.addNumber(spec.planner ? 1 : 0);
  // An absent planner input hashes as the empty one did.
  hash.addText(spec.plannerInput().value_or(std::string()));
  return hash.hex();
}

} // namespace ledger
