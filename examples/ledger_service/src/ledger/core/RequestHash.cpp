#include "ledger/core/RequestHash.hpp"

#include <set>

#include <boxpp/Fnv1a.hpp>

namespace ledger
{

namespace
{

void addAccount(boxpp::Fnv1a& hash, const Account& account) noexcept
{
  hash.addNumber(ledger_api::toInt(account.type_id()));
  hash.addNumber(account.owner_id().value());
  hash.addNumber(ledger_api::toInt(account.money_type_id()));
  hash.addNumber(ledger_api::toInt(account.currency_id()));
  hash.addText(account.ref().value());
}

} // namespace

// The bytes it hashes, in this order, are those of the hashes already stored: keep them.
std::string requestHash(const JournalEntrySpec& spec, const ServiceName& service) noexcept
{
  boxpp::Fnv1a hash;
  hash.addNumber(ledger_api::toInt(spec.operation_id()));
  hash.addNumber(spec.operation_version().value());
  hash.addNumber(ledger_api::toInt(spec.reason_id()));
  hash.addText(service.value());
  hash.addNumber(spec.links().size());
  for (const JournalEntryLink& link : std::set<JournalEntryLink>(spec.links().begin(), spec.links().end()))
  {
    hash.addNumber(ledger_api::toInt(link.type_id()));
    hash.addText(link.ref().value());
  }

  hash.addNumber(spec.transfers().size());
  for (const TransferLine& transfer : spec.transfers())
  {
    addAccount(hash, transfer.from());
    addAccount(hash, transfer.to());
    hash.addNumber(static_cast<std::uint64_t>(transfer.amount().value()));
    hash.addOptionalText(transfer.group_ref() ? std::optional<std::string>(transfer.group_ref()->value()) : std::nullopt);
  }

  hash.addNumber(spec.reads().size());
  for (const Account& account : spec.reads())
  {
    addAccount(hash, account);
  }

  hash.addNumber(spec.acts_on().size());
  for (const JournalEntryId& actedOn : spec.acts_on())
  {
    hash.addNumber(actedOn.value());
  }

  hash.addNumber(spec.close_after().size());
  for (const Account& account : spec.close_after())
  {
    addAccount(hash, account);
  }

  hash.addNumber(spec.planner ? 1 : 0);
  // An absent planner input hashes as the empty one did.
  hash.addText(spec.planner_input().value_or(std::string()));
  return hash.hex();
}

} // namespace ledger
