// What a player sees of their cards and accounts (today's getCardMasks, PD:462-500, getPlayerPaymentAccounts,
// PPM:223-246, validateCardNumber's mask, DA:911-922), the PRM approval's comment (DA:1932-1934) and the net
// deposit (GE:1282-1326).

#include "billing/accounts/CardMaskOrder.hpp"
#include "billing/accounts/CardValidations.hpp"
#include "billing/accounts/PaymentAccountList.hpp"
#include "billing/catalog/NetDeposits.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "billing/deposits/DepositApprovals.hpp"
#include "generated/cpp/models/requests/DepositApproveByPrmValidator.hpp"
#include "generated/cpp/models/requests/NetDepositQueryValidator.hpp"
#include "generated/cpp/models/storage/PaymentTransactionDataValidator.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodDataValidator.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

template<typename Strong, typename Raw>
Strong typed(const Raw& value)
{
  const std::optional<Strong> made = Strong::create(value).value;
  if (!made)
  {
    boxpp::fatal("a test value breaks its type");
  }
  return *made;
}

std::vector<std::string> texts(const std::vector<billing_api::CardMask>& masks)
{
  std::vector<std::string> values;
  for (const billing_api::CardMask& mask : masks)
  {
    values.push_back(mask.value());
  }
  return values;
}

PlayerPaymentMethodData method(std::int64_t id, billing_api::PspId provider, const std::optional<std::string>& account)
{
  return billing::expectValid(
    PlayerPaymentMethodDataValidator::create(PlayerPaymentMethodData::Fields{
      .id                       = typed<billing_api::PlayerPaymentMethodId>(id),
      .player_id                = typed<billing_api::PlayerId>(std::uint64_t{7}),
      .psp_id                   = provider,
      .data                     = typed<billing_api::ProviderPayload>(std::string()),
      .payment_account          = account ? std::optional<billing_api::PaymentAccount>(typed<billing_api::PaymentAccount>(*account)) : std::nullopt,
      .payment_method_status_id = billing_api::PaymentMethodStatus::Active,
      .created_at               = std::chrono::system_clock::time_point{},
    }),
    "PlayerPaymentMethodData");
}

PaymentTransactionData approvedRow(std::int64_t id, billing_api::TransactionType type, billing_api::Currency currency, std::int64_t amount, std::int64_t second)
{
  return billing::expectValid(PaymentTransactionDataValidator::create(PaymentTransactionData::Fields{
                                .id                              = typed<billing_api::PaymentTransactionRowId>(id),
                                .uuid                            = typed<boxpp::Uuid>(std::string("cccccccc-3333-4333-8333-333333333333")),
                                .player_id                       = typed<billing_api::PlayerId>(std::uint64_t{7}),
                                .type_id                         = type,
                                .money_type_id                   = billing_api::MoneyType::RealMoney,
                                .currency_id                     = currency,
                                .amount                          = billing::deposits::anyCents(amount),
                                .fee                             = billing::deposits::nonNegativeCents(0),
                                .country_tax                     = billing::deposits::nonNegativeCents(0),
                                .resolution_id                   = std::nullopt,
                                .psp_id                          = billing_api::PspId::Payplay,
                                .player_payment_method_id        = std::nullopt,
                                .payment_provider_transaction_id = std::nullopt,
                                .request_to_payment_provider     = std::nullopt,
                                .payment_provider_response       = std::nullopt,
                                .commentary                      = std::nullopt,
                                .fiscal_receipt_id               = std::nullopt,
                                .created_at                      = std::chrono::system_clock::time_point(std::chrono::seconds(second)),
                              }),
                              "PaymentTransactionData");
}

TEST(CardMaskOrder, LatestDepositCardFirst)
{
  const std::vector<billing_api::CardMask> masks{
    typed<billing_api::CardMask>(std::string("111111+1111")),
    typed<billing_api::CardMask>(std::string("222222+2222")),
    typed<billing_api::CardMask>(std::string("333333+3333")),
  };
  EXPECT_EQ(texts(billing::accounts::orderedCardMasks(masks, std::string(R"({"bin":"222222","last-four-digits":"2222"})"))),
            (std::vector<std::string>{"222222+2222", "111111+1111", "333333+3333"}));
  EXPECT_EQ(texts(billing::accounts::orderedCardMasks(masks, std::string(R"({"bin":"999999","last-four-digits":"2222"})"))),
            (std::vector<std::string>{"111111+1111", "222222+2222", "333333+3333"}));
  EXPECT_EQ(texts(billing::accounts::orderedCardMasks(masks, std::string("[1,2]"))), (std::vector<std::string>{"111111+1111", "222222+2222", "333333+3333"}));
  EXPECT_EQ(texts(billing::accounts::orderedCardMasks(masks, std::nullopt)), (std::vector<std::string>{"111111+1111", "222222+2222", "333333+3333"}));
}

TEST(PaymentAccountList, IbansMaskedApart)
{
  const PaymentAccounts accounts = billing::accounts::paymentAccountsOf({
    method(1, billing_api::PspId::PayplaceCard, std::string("512381+0000")),
    method(2, billing_api::PspId::PayplaceIban, std::string("UA21 3223 1300 0002 6007 2335 6600 1")),
    method(3, billing_api::PspId::P2Pay, std::nullopt),
  });
  ASSERT_EQ(accounts.cards().size(), 1U);
  EXPECT_EQ(accounts.cards().at(0).mask(), "512381+0000");
  ASSERT_EQ(accounts.ibans().size(), 1U);
  EXPECT_EQ(accounts.ibans().at(0).mask(), "UA213223+6001");
  EXPECT_EQ(accounts.ibans().at(0).id().value(), 2);
}

TEST(CardValidations, Mask)
{
  EXPECT_EQ(billing::accounts::cardMaskOf("4111111111111111"), std::optional<std::string>("411111+1111"));
  EXPECT_FALSE(billing::accounts::cardMaskOf("411111111111111").has_value());
  EXPECT_FALSE(billing::accounts::cardMaskOf("41111a1111111111").has_value());
}

TEST(DepositApprovals, Comment)
{
  const DepositApproveByPrm byTelegram = billing::expectValid(DepositApproveByPrmValidator::create(DepositApproveByPrm::Fields{
                                                                .transaction_uuid = typed<boxpp::Uuid>(std::string("cccccccc-3333-4333-8333-333333333333")),
                                                                .telegram_user_id = typed<billing_api::TelegramUserId>(std::uint64_t{42}),
                                                                .comment          = typed<billing_api::ManagerComment>(std::string("ignored")),
                                                              }),
                                                              "DepositApproveByPrm");
  EXPECT_EQ(billing::deposits::approvalComment(byTelegram), "Deposit approved by Telegram user id: 42");
  const DepositApproveByPrm byText = billing::expectValid(DepositApproveByPrmValidator::create(DepositApproveByPrm::Fields{
                                                            .transaction_uuid = typed<boxpp::Uuid>(std::string("cccccccc-3333-4333-8333-333333333333")),
                                                            .telegram_user_id = std::nullopt,
                                                            .comment          = typed<billing_api::ManagerComment>(std::string("paid by hand")),
                                                          }),
                                                          "DepositApproveByPrm");
  EXPECT_EQ(billing::deposits::approvalComment(byText), "paid by hand");
}

TEST(NetDeposits, DepositsPlusWithdrawals)
{
  const NetDepositQuery query = billing::expectValid(NetDepositQueryValidator::create(NetDepositQuery::Fields{
                                                       .player_id     = typed<billing_api::PlayerId>(std::uint64_t{7}),
                                                       .money_type_id = billing_api::MoneyType::RealMoney,
                                                       .currency_id   = billing_api::Currency::USD,
                                                     }),
                                                     "NetDepositQuery");
  const NetDeposit net        = billing::catalog::netDepositOf(
    {
      approvedRow(1, billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider, billing_api::Currency::USD, 1000, 300),
      approvedRow(2, billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider, billing_api::Currency::USD, 400, 100),
      approvedRow(3, billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider, billing_api::Currency::EUR, 9999, 50),
    },
    query);
  // Bug B24, kept: the withdrawal is added.
  EXPECT_EQ(net.value().value(), 1400);
  ASSERT_TRUE(net.from().has_value());
  ASSERT_TRUE(net.to().has_value());
  EXPECT_EQ(*net.from(), std::chrono::system_clock::time_point(std::chrono::seconds(100)));
  EXPECT_EQ(*net.to(), std::chrono::system_clock::time_point(std::chrono::seconds(300)));
  EXPECT_FALSE(billing::catalog::netDepositOf({}, query).from().has_value());
}

} // namespace
