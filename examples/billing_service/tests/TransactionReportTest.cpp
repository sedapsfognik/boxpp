// The transaction list and its CSV report (today's getTransactionsJson and transactionsJsonToString,
// GE:358-528), the Risk Manager's comment on a row (RiskReviewUtils.h) and the report's days.

#include "billing/core/ExpectValid.hpp"
#include "billing/deposits/CentsValues.hpp"
#include "billing/transactions/PaymentGroups.hpp"
#include "billing/transactions/ReportCsv.hpp"
#include "billing/transactions/ReportDays.hpp"
#include "billing/transactions/RiskComment.hpp"
#include "billing/transactions/TransactionTypeSets.hpp"
#include "billing/transactions/TransactionViews.hpp"
#include "generated/cpp/models/storage/PaymentTransactionDataValidator.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <gtest/gtest.h>

namespace
{

using billing::transactions::dayEnd;
using billing::transactions::dayStart;
using billing::transactions::latestOfPayments;
using billing::transactions::payplaceFailureReasonId;
using billing::transactions::reportableTypes;
using billing::transactions::reportTypeName;
using billing::transactions::riskReviewComment;
using billing::transactions::searchedStatuses;
using billing::transactions::transactionsCsv;
using billing::transactions::transactionView;
using billing::transactions::utcTimestampText;
using billing_api::TransactionType;

const std::string first  = "aaaaaaaa-1111-4111-8111-111111111111";
const std::string second = "bbbbbbbb-2222-4222-8222-222222222222";

// 2024-05-01 12:34:56 UTC.
const std::chrono::system_clock::time_point may1 = std::chrono::system_clock::time_point(std::chrono::seconds(1714566896));

boxpp::Uuid uuidOf(const std::string& text)
{
  const std::optional<boxpp::Uuid> made = boxpp::Uuid::create(text).value;
  if (!made)
  {
    boxpp::fatal("a test uuid isn't one");
  }
  return *made;
}

billing_api::DateText dateOf(const std::string& text)
{
  const std::optional<billing_api::DateText> made = billing_api::DateText::create(text).value;
  if (!made)
  {
    boxpp::fatal("a test date isn't a DateText");
  }
  return *made;
}

PaymentTransactionData row(std::int64_t id,
                           const std::string& uuid,
                           TransactionType type,
                           std::int64_t amount,
                           std::chrono::system_clock::time_point createdAt,
                           billing_api::PspId provider                = billing_api::PspId::Payplay,
                           const std::optional<std::string>& response = std::nullopt)
{
  const std::optional<billing_api::PaymentTransactionRowId> rowId = billing_api::PaymentTransactionRowId::create(id).value;
  const std::optional<billing_api::PlayerId> player               = billing_api::PlayerId::create(std::uint64_t{7}).value;
  const std::optional<billing_api::ProviderPayload> stored        = response ? billing_api::ProviderPayload::create(*response).value : std::nullopt;
  if (!rowId || !player || (response && !stored))
  {
    boxpp::fatal("a test row breaks its types");
  }
  return billing::expectValid(PaymentTransactionDataValidator::create(PaymentTransactionData::Fields{
                                .id                              = *rowId,
                                .uuid                            = uuidOf(uuid),
                                .player_id                       = *player,
                                .type_id                         = type,
                                .money_type_id                   = billing_api::MoneyType::RealMoney,
                                .currency_id                     = billing_api::Currency::USD,
                                .amount                          = billing::deposits::anyCents(amount),
                                .fee                             = billing::deposits::nonNegativeCents(0),
                                .country_tax                     = billing::deposits::nonNegativeCents(0),
                                .resolution_id                   = std::nullopt,
                                .psp_id                          = provider,
                                .player_payment_method_id        = std::nullopt,
                                .payment_provider_transaction_id = std::nullopt,
                                .request_to_payment_provider     = std::nullopt,
                                .payment_provider_response       = stored,
                                .commentary                      = std::nullopt,
                                .fiscal_receipt_id               = std::nullopt,
                                .created_at                      = createdAt,
                              }),
                              "PaymentTransactionData");
}

TEST(TransactionReport, TimestampAsToday)
{
  EXPECT_EQ(utcTimestampText(may1), "2024-05-01 12:34:56.000000");
  EXPECT_EQ(utcTimestampText(may1 + std::chrono::microseconds(1500)), "2024-05-01 12:34:56.001500");
  EXPECT_EQ(utcTimestampText(std::chrono::system_clock::time_point{}), "1970-01-01 00:00:00.000000");
}

TEST(TransactionReport, TypeNames)
{
  EXPECT_EQ(reportTypeName(TransactionType::DepositLinkExpired), "ExpireDepositLink");
  EXPECT_EQ(reportTypeName(TransactionType::DepositWebhookApprovedByPaymentProvider), "DepositWebhookApprovedByPaymentProvider");
}

TEST(TransactionReport, CsvGroupedByUuid)
{
  const std::vector<TransactionView> views{
    transactionView(row(9, second, TransactionType::WithdrawalRequestedByPlayer, 2550, may1), false),
    transactionView(row(4, first, TransactionType::DepositLinkExpired, 1029, may1 - std::chrono::hours(1)), false),
  };
  EXPECT_EQ(transactionsCsv(views),
            "UUID,TYPE,PAYMENT PROVIDER,CURRENCY,AMOUNT,TIMESTAMP(UTC)\n"
            "aaaaaaaa-1111-4111-8111-111111111111,ExpireDepositLink,Payplay,USD,10.29,2024-05-01 11:34:56.000000\n"
            "\n"
            "bbbbbbbb-2222-4222-8222-222222222222,WithdrawalRequestedByPlayer,Payplay,USD,25.50,2024-05-01 12:34:56.000000\n"
            "\n");
}

TEST(TransactionReport, CsvEmpty)
{
  EXPECT_EQ(transactionsCsv({}), "UUID,TYPE,PAYMENT PROVIDER,CURRENCY,AMOUNT,TIMESTAMP(UTC)\n");
}

TEST(TransactionList, LatestRowsFilteredByFirstTimeAndLatestStatus)
{
  const std::vector<PaymentTransactionData> rows{
    row(1, first, TransactionType::DepositRequestedByPlayer, 1000, may1 - std::chrono::hours(48)),
    row(2, second, TransactionType::DepositRequestedByPlayer, 500, may1),
    row(3, first, TransactionType::DepositWebhookApprovedByPaymentProvider, 1000, may1),
    row(4, second, TransactionType::DepositLinkGeneratedByPaymentProvider, 500, may1),
  };
  const std::vector<PaymentTransactionData> all = latestOfPayments(rows, std::nullopt, std::nullopt, reportableTypes());
  ASSERT_EQ(all.size(), 2U);
  EXPECT_EQ(all.at(0).id().value(), 4);
  EXPECT_EQ(all.at(1).id().value(), 3);
  // The time bounds apply to the first row: the first payment started two days before.
  const std::vector<PaymentTransactionData> recent = latestOfPayments(rows, may1 - std::chrono::hours(1), std::nullopt, reportableTypes());
  ASSERT_EQ(recent.size(), 1U);
  EXPECT_EQ(recent.at(0).id().value(), 4);
  // The statuses apply to the latest row.
  const std::vector<PaymentTransactionData> approved =
    latestOfPayments(rows, std::nullopt, std::nullopt, {TransactionType::DepositWebhookApprovedByPaymentProvider});
  ASSERT_EQ(approved.size(), 1U);
  EXPECT_EQ(approved.at(0).id().value(), 3);
  EXPECT_TRUE(latestOfPayments(rows, std::nullopt, std::nullopt, {TransactionType::DepositRequestedByPlayer}).empty());
}

TEST(TransactionList, SearchedStatuses)
{
  EXPECT_EQ(searchedStatuses({}), reportableTypes());
  EXPECT_EQ(searchedStatuses({TransactionType::DepositWebhookDispute}), reportableTypes());
  EXPECT_EQ(searchedStatuses({TransactionType::DepositWebhookDispute, TransactionType::WithdrawalRequestedByPlayer}),
            (std::vector<TransactionType>{TransactionType::WithdrawalRequestedByPlayer}));
}

TEST(TransactionList, Days)
{
  ASSERT_TRUE(dayStart(dateOf("2024-05-01")).has_value());
  EXPECT_EQ(utcTimestampText(*dayStart(dateOf("2024-05-01"))), "2024-05-01 00:00:00.000000");
  EXPECT_EQ(utcTimestampText(*dayEnd(dateOf("2024-05-01"))), "2024-05-01 23:59:59.000000");
  EXPECT_FALSE(dayStart(dateOf("2024-02-30")).has_value());
  EXPECT_FALSE(dayEnd(dateOf("2023-13-01")).has_value());
}

TEST(TransactionViewOfRow, RiskComment)
{
  EXPECT_EQ(riskReviewComment(R"({"stage":"risk_manager_review","comment":"looks fine"})"), std::optional<std::string>("looks fine"));
  EXPECT_EQ(riskReviewComment(R"([{"stage":"risk_manager_review","entries":[{"text":"a"},{"text":"b"},{"x":1}]}])"), std::optional<std::string>("b"));
  EXPECT_FALSE(riskReviewComment(R"({"stage":"other","comment":"x"})").has_value());
  EXPECT_FALSE(riskReviewComment("not json").has_value());
  EXPECT_FALSE(riskReviewComment("").has_value());
}

TEST(TransactionViewOfRow, PayplaceFailureReason)
{
  const std::string declined = R"({"data":{"attributes":{"failure_reason":"foreign_card"}}})";
  EXPECT_EQ(
    payplaceFailureReasonId(row(1, first, TransactionType::DepositWebhookDeclinedByPaymentProvider, 1, may1, billing_api::PspId::PayplaceCard, declined)),
    std::optional<std::uint32_t>(7));
  const std::string none = R"({"data":{"attributes":{"failure_reason":null}}})";
  EXPECT_EQ(payplaceFailureReasonId(row(1, first, TransactionType::DepositWebhookDeclinedByPaymentProvider, 1, may1, billing_api::PspId::PayplaceIban, none)),
            std::optional<std::uint32_t>(0));
  EXPECT_FALSE(payplaceFailureReasonId(row(1, first, TransactionType::DepositWebhookDeclinedByPaymentProvider, 1, may1, billing_api::PspId::Payplay, declined))
                 .has_value());
  EXPECT_FALSE(payplaceFailureReasonId(row(1, first, TransactionType::DepositWebhookDeclinedByPaymentProvider, 1, may1, billing_api::PspId::PayplaceCard, "{}"))
                 .has_value());
}

} // namespace
