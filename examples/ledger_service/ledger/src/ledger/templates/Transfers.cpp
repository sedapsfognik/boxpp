#include "ledger/templates/Transfers.hpp"

#include "TransferLineValidator.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/core/StableText.hpp"

#include <string>
#include <utility>

namespace ledger::templates
{

TransferLine transfer(const Account& fromAccount, const Account& toAccount, const PositiveCents& amount, const std::optional<GroupRef>& group) noexcept
{
  return expectValid(TransferLineValidator::create({
                       .from      = fromAccount,
                       .to        = toAccount,
                       .amount    = amount,
                       .group_ref = group,
                     }),
                     "a transfer");
}

Result<TransferLine> transfer(const Account& fromAccount, const Account& toAccount, const Cents& amount, const std::optional<GroupRef>& group) noexcept
{
  const Result<PositiveCents> moved = asResult(PositiveCents::create(amount.value()));
  if (!moved.value)
  {
    return Result<TransferLine>::fail("transfer of " + std::to_string(amount.value()) + " (" + stableText(fromAccount) + " -> " + stableText(toAccount) +
                                      "): " + moved.error);
  }
  return Result<TransferLine>::of(transfer(fromAccount, toAccount, *moved.value, group));
}

PositiveCents one() noexcept
{
  return expectValid(PositiveCents::create(1), "one");
}

Result<std::optional<TransferLine>>
transferIfAny(const Account& fromAccount, const Account& toAccount, const Cents& amount, const std::optional<GroupRef>& group) noexcept
{
  if (amount == 0)
  {
    return Result<std::optional<TransferLine>>::of(std::nullopt);
  }
  const Result<TransferLine> line = transfer(fromAccount, toAccount, amount, group);
  return line.value ? Result<std::optional<TransferLine>>::of(*line.value) : Result<std::optional<TransferLine>>::fail(line.error);
}

Plan moves(std::initializer_list<Result<std::optional<TransferLine>>> transfers, std::vector<Account> closeAfter) noexcept
{
  std::vector<TransferLine> lines;
  lines.reserve(transfers.size());
  for (const Result<std::optional<TransferLine>>& transferResult : transfers)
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
