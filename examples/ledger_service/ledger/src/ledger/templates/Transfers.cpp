#include "ledger/templates/Transfers.hpp"

#include "TransferLineValidator.hpp"
#include "ledger/core/Certain.hpp"
#include "ledger/core/Made.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/core/ToText.hpp"

#include <string>
#include <utility>

namespace ledger::templates
{

TransferLine transfer(const Account& fromAccount, const Account& toAccount, const PositiveCents& amount, const std::optional<GroupRef>& group) noexcept
{
  return certain(TransferLineValidator::create({
                   .from      = fromAccount,
                   .to        = toAccount,
                   .amount    = amount,
                   .group_ref = group,
                 }),
                 "a transfer");
}

Result<TransferLine> transfer(const Account& fromAccount, const Account& toAccount, const Amount amount, const std::optional<GroupRef>& group) noexcept
{
  const auto moved = made(PositiveCents::create(amount));
  if (!moved.value)
  {
    return Result<TransferLine>::fail("transfer of " + std::to_string(amount) + " (" + toText(fromAccount) + " -> " + toText(toAccount) + "): " + moved.error);
  }
  return Result<TransferLine>::of(transfer(fromAccount, toAccount, *moved.value, group));
}

PositiveCents one() noexcept
{
  return certain(PositiveCents::create(1), "one");
}

Result<std::optional<TransferLine>>
transferIfAny(const Account& fromAccount, const Account& toAccount, const Amount amount, const std::optional<GroupRef>& group) noexcept
{
  if (amount == 0)
  {
    return Result<std::optional<TransferLine>>::of(std::nullopt);
  }
  const auto line = transfer(fromAccount, toAccount, amount, group);
  return line.value ? Result<std::optional<TransferLine>>::of(*line.value) : Result<std::optional<TransferLine>>::fail(line.error);
}

Plan moves(std::initializer_list<Result<std::optional<TransferLine>>> transfers, std::vector<Account> closeAfter) noexcept
{
  std::vector<TransferLine> lines;
  lines.reserve(transfers.size());
  for (const auto& transferResult : transfers)
  {
    if (!transferResult.value)
    {
      return rejected(transferResult.error);
    }
    if (*transferResult.value)
    {
      lines.push_back(**transferResult.value);
    }
  }
  return planned(std::move(lines), std::move(closeAfter));
}

} // namespace ledger::templates
