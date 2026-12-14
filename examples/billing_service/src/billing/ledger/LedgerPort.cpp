#include "billing/ledger/LedgerPort.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "generated/cpp/clients/LedgerServiceAdminClient.hpp"
#include "generated/cpp/clients/LedgerServicePublicClient.hpp"
#include "generated/cpp/enums/LedgerCallConversions.hpp"
#include "generated/cpp/enums/PostingResultConversions.hpp"
#include "generated/cpp/models/core/PostingAnswerValidator.hpp"
#include "generated/cpp/models/requests/PlayerRefValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestedValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalReturnedValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalWithheldValidator.hpp"
#include "generated/cpp/models/rmq/DepositApprovedValidator.hpp"
#include "generated/cpp/models/rmq/WithdrawalPaidValidator.hpp"

#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/Fatal.hpp>

namespace billing::ledger
{

namespace
{

PostingAnswer answerOf(billing_api::PostingVerdict verdict, std::optional<billing_api::PostingResult> result, std::optional<std::string> error) noexcept
{
  return expectValid(PostingAnswerValidator::create(PostingAnswer::Fields{
                       .verdict = verdict,
                       .result  = result,
                       .error   = std::move(error),
                     }),
                     "PostingAnswer");
}

// A batch of one's answer: its only Receipt's result.
PostingAnswer answerOfReceipts(const boxpp::ClientResult<std::vector<Receipt>>& answer) noexcept
{
  if (!answer.ok() || !answer.data)
  {
    return answerOf(billing_api::PostingVerdict::Unavailable, std::nullopt, "the ledger: " + answer.error.value_or("no answer"));
  }
  const Receipt* const receipt = boxpp::firstOf(*answer.data);
  if (!receipt)
  {
    return answerOf(billing_api::PostingVerdict::Unavailable, std::nullopt, "the ledger answered no receipt");
  }
  const billing_api::PostingResult result = receipt->result();
  const std::optional<std::string> error  = receipt->error() ? std::optional<std::string>(std::string(receipt->error()->value())) : std::nullopt;
  if (result == billing_api::PostingResult::Posted || result == billing_api::PostingResult::AlreadyPosted ||
      result == billing_api::PostingResult::NothingToPost)
  {
    return answerOf(billing_api::PostingVerdict::Posted, result, std::nullopt);
  }
  if (result == billing_api::PostingResult::Unavailable || result == billing_api::PostingResult::RetryTransaction)
  {
    return answerOf(billing_api::PostingVerdict::Unavailable, result, error);
  }
  return answerOf(billing_api::PostingVerdict::Refused, result, error.value_or(billing_api::toStringStd(result)));
}

// The posting's body as its request model, sent through `send` as a batch of one.
template<typename Model, typename Validator, typename Send>
PostingAnswer sendAs(const LedgerPostingData& posting, const Send& send) noexcept
{
  const boxpp::CreateResult<Model> request = modelOfJson<Model, Validator>(std::string(posting.body().value()));
  if (!request.model)
  {
    return answerOf(billing_api::PostingVerdict::Refused, std::nullopt, "the outbox row's body isn't its request: " + request.error.value_or(""));
  }
  return answerOfReceipts(send(std::vector<Model>{*request.model}));
}

} // namespace

LedgerPort::LedgerPort(std::shared_ptr<billing_api::LedgerServiceAdminClient> admin, std::shared_ptr<billing_api::LedgerServicePublicClient> reads) noexcept
  : admin_(std::move(admin))
  , reads_(std::move(reads))
{
}

PostingAnswer LedgerPort::post(const LedgerPostingData& posting) const noexcept
{
  if (!admin_)
  {
    return answerOf(billing_api::PostingVerdict::Unavailable, std::nullopt, "no ledger client");
  }
  billing_api::LedgerServiceAdminClient& admin = *admin_;
  switch (posting.call())
  {
    case billing_api::LedgerCall::DepositApprove:
      return sendAs<DepositApproved, DepositApprovedValidator>(posting,
                                                               [&admin](const std::vector<DepositApproved>& batch)
                                                               {
                                                                 return admin.httpAdminPostDepositApprove(batch);
                                                               });
    case billing_api::LedgerCall::WithdrawalRequest:
      return sendAs<WithdrawalRequested, WithdrawalRequestedValidator>(posting,
                                                                       [&admin](const std::vector<WithdrawalRequested>& batch)
                                                                       {
                                                                         return admin.httpAdminPostWithdrawalRequest(batch);
                                                                       });
    case billing_api::LedgerCall::WithdrawalPay:
      return sendAs<WithdrawalPaid, WithdrawalPaidValidator>(posting,
                                                             [&admin](const std::vector<WithdrawalPaid>& batch)
                                                             {
                                                               return admin.httpAdminPostWithdrawalPay(batch);
                                                             });
    case billing_api::LedgerCall::WithdrawalReturn:
      return sendAs<WithdrawalReturned, WithdrawalReturnedValidator>(posting,
                                                                     [&admin](const std::vector<WithdrawalReturned>& batch)
                                                                     {
                                                                       return admin.httpAdminPostWithdrawalReturn(batch);
                                                                     });
    case billing_api::LedgerCall::WithdrawalWithhold:
      return sendAs<WithdrawalWithheld, WithdrawalWithheldValidator>(posting,
                                                                     [&admin](const std::vector<WithdrawalWithheld>& batch)
                                                                     {
                                                                       return admin.httpAdminPostWithdrawalWithhold(batch);
                                                                     });
    case billing_api::LedgerCall::DepositHold:
    case billing_api::LedgerCall::DepositRelease:
    case billing_api::LedgerCall::DepositRefund:
    case billing_api::LedgerCall::DepositChargeBack:
      // TODO(billing): today's code moves no money on these (a PRM hold is a row only, a refund is the
      // provider's); the ledger's operations are there for when billing books them (COMPATIBILITY.md #80-82).
      return answerOf(billing_api::PostingVerdict::Refused, std::nullopt, "billing doesn't book " + billing_api::toStringStd(posting.call()) + " yet");
  }
  return answerOf(billing_api::PostingVerdict::Refused, std::nullopt, "unknown ledger call");
}

Outcome<billing_api::Cents> LedgerPort::availableBalance(const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) const noexcept
{
  if (!reads_)
  {
    return Outcome<billing_api::Cents>::fail(unavailable("no ledger client"));
  }
  const PlayerRef ref                                = expectValid(PlayerRefValidator::create(player), "PlayerRef");
  const boxpp::ClientResult<PlayerBalances> balances = reads_->playerBalances(ref);
  if (!balances.ok() || !balances.data)
  {
    return Outcome<billing_api::Cents>::fail(unavailable("the ledger's balances: " + balances.error.value_or("no answer")));
  }
  for (const AccountBalance& account : balances.data->accounts())
  {
    if (account.type_id() == billing_api::AccountType::PlayerAvailable && account.money_type_id() == moneyConfig.money_type_id() &&
        account.currency_id() == moneyConfig.currency_id())
    {
      return Outcome<billing_api::Cents>::of(account.balance());
    }
  }
  // No such account yet: nothing available.
  const std::optional<billing_api::Cents> zero = billing_api::Cents::create(0).value;
  if (!zero)
  {
    boxpp::fatal("0 is not Cents");
  }
  return Outcome<billing_api::Cents>::of(*zero);
}

} // namespace billing::ledger
