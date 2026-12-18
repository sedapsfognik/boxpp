// The cashier's decision (BillingService::getCashierEntries and its parts, src/service/CashierPsps.cpp): pure
// functions of what the operation read, tested without a storage, account_service or the exchange rates.
#include "generated/cpp/models/account/BillingPlayerProfileValidator.hpp"
#include "generated/cpp/models/storage/PaymentTransactionDataValidator.hpp"
#include "generated/cpp/models/storage/PspDataValidator.hpp"
#include "generated/cpp/models/storage/PspHintsDataValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/deposits/CentsValues.hpp"
#include "service/BillingService.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <boxpp/types/UuidGeneration.hpp>
#include <gtest/gtest.h>

namespace
{

constexpr std::uint32_t kMaxHints = 8;

billing_api::CentsOrZero getCents(const std::int64_t value)
{
  return billing::deposits::getNonNegativeCents(value);
}

billing_api::PlayerId playerId()
{
  const std::optional<billing_api::PlayerId> made = billing_api::PlayerId::create(42).value;
  if (!made)
  {
    boxpp::fatal("a test player id refused");
  }

  return *made;
}

BillingPlayerProfile getProfile(const bool hasDepositLimit, const std::optional<std::int64_t> remaining)
{
  return billing::expectValid(BillingPlayerProfileValidator::create({
                                .playerId              = playerId(),
                                .hasDepositLimit       = hasDepositLimit,
                                .depositLimitRemaining = remaining ? std::optional<billing_api::CentsOrZero>(getCents(*remaining)) : std::nullopt,
                                .isBonusPlayer         = false,
                              }),
                              "BillingPlayerProfile");
}

PspData getPsp(const billing_api::PspId id, const billing_api::Currency currency, const std::int64_t depositFeeCents)
{
  const std::optional<billing_api::PspName> name = billing_api::PspName::create("TestPsp").value;
  if (!name)
  {
    boxpp::fatal("a test provider name refused");
  }

  return billing::expectValid(PspDataValidator::create({
                                .id                  = id,
                                .name                = *name,
                                .currencyId          = currency,
                                .depositFeeRatio     = std::nullopt,
                                .depositFeeCents     = getCents(depositFeeCents),
                                .withdrawalFeeRatio  = std::nullopt,
                                .withdrawalFeeCents  = getCents(0),
                                .logoUrl             = std::nullopt,
                                .exposureRuleApplies = false,
                                .active              = true,
                                .createdAt           = std::chrono::system_clock::time_point{},
                                .updatedAt           = std::chrono::system_clock::time_point{},
                                .archivedAt          = std::nullopt,
                              }),
                              "PspData");
}

PspHintsData getHints(const billing_api::PspId id, const billing_api::Currency currency)
{
  return billing::expectValid(PspHintsDataValidator::create({
                                .pspId             = id,
                                .currencyId        = currency,
                                .minDeposit        = getCents(1000),
                                .maxDeposit        = getCents(100000),
                                .defaultDeposit    = getCents(5000),
                                .depositHints      = {getCents(2000), getCents(5000)},
                                .withdrawalSteps   = {getCents(1000)},
                                .maxWithdrawal     = getCents(100000),
                                .defaultWithdrawal = getCents(5000),
                                .withdrawalHints   = {getCents(2000)},
                              }),
                              "PspHintsData");
}

PaymentTransactionData withdrawal(const billing_api::MoneyType moneyType, const billing_api::Currency currency)
{
  const std::optional<billing_api::PaymentTransactionRowId> id = billing_api::PaymentTransactionRowId::create(7).value;
  const std::optional<billing_api::Cents> amount               = billing_api::Cents::create(1000).value;
  if (!id || !amount)
  {
    boxpp::fatal("test values refused");
  }

  return billing::expectValid(PaymentTransactionDataValidator::create({
                                .id          = *id,
                                .uuid        = boxpp::generateUuid(),
                                .playerId    = playerId(),
                                .typeId      = billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
                                .moneyTypeId = moneyType,
                                .currencyId  = currency,
                                .amount      = *amount,
                                .fee         = getCents(0),
                                .countryTax  = getCents(0),
                                .pspId       = billing_api::PspId::PayplaceIban,
                                .createdAt   = std::chrono::system_clock::now(),
                              }),
                              "PaymentTransactionData");
}

} // namespace

TEST(CashierPsps, NoProviderForAPlayerWithoutADepositLimit)
{
  const std::vector<PspData> catalog      = {getPsp(billing_api::PspId::PayplaceIban, billing_api::Currency::UAH, 0)};
  const std::vector<PspHintsData> visible = {getHints(billing_api::PspId::PayplaceIban, billing_api::Currency::UAH)};

  const boxpp::ServiceResult<CashierPsps> withoutRow =
    BillingService::getCashierEntries(getProfile(false, 5000), visible, catalog, {}, billing_api::Currency::USD, {}, kMaxHints);

  const boxpp::ServiceResult<CashierPsps> withoutRemainder =
    BillingService::getCashierEntries(getProfile(true, std::nullopt), visible, catalog, {}, billing_api::Currency::USD, {}, kMaxHints);

  ASSERT_TRUE(withoutRow.ok());
  ASSERT_TRUE(withoutRemainder.ok());
  EXPECT_TRUE(withoutRow.value->psps().empty());
  EXPECT_TRUE(withoutRemainder.value->psps().empty());
}

TEST(CashierPsps, OneEntryPerVisibleHintsRow)
{
  const std::vector<PspData> catalog = {getPsp(billing_api::PspId::PayplaceIban, billing_api::Currency::UAH, 0),
                                        getPsp(billing_api::PspId::P2Pay, billing_api::Currency::USD, 0)};

  const std::vector<PspHintsData> visible = {getHints(billing_api::PspId::PayplaceIban, billing_api::Currency::UAH),
                                             getHints(billing_api::PspId::P2Pay, billing_api::Currency::USD)};

  const boxpp::ServiceResult<CashierPsps> entries =
    BillingService::getCashierEntries(getProfile(true, 5000), visible, catalog, {}, billing_api::Currency::USD, {}, kMaxHints);

  ASSERT_TRUE(entries.ok());
  EXPECT_EQ(entries.value->psps().size(), 2U);
}

TEST(CashierPsps, AHintsRowOfAnUnknownProviderIsInternal)
{
  const std::vector<PspData> catalog      = {getPsp(billing_api::PspId::PayplaceIban, billing_api::Currency::UAH, 0)};
  const std::vector<PspHintsData> visible = {getHints(billing_api::PspId::P2Pay, billing_api::Currency::USD)};

  const boxpp::ServiceResult<CashierPsps> entries =
    BillingService::getCashierEntries(getProfile(true, 5000), visible, catalog, {}, billing_api::Currency::USD, {}, kMaxHints);

  ASSERT_FALSE(entries.ok());
  EXPECT_EQ(entries.error->type(), boxpp::ServiceErrorType::Internal);
}

TEST(CashierPsps, TheFeeIsInTheBaseCurrencyOnlyWhenConverted)
{
  const PspData psp = getPsp(billing_api::PspId::PayplaceIban, billing_api::Currency::UAH, 4100);

  // A USD entry with the base currency USD and a conversion: the converted fee, in USD.
  const FundsOrZero converted = BillingService::getDepositFeeOf(psp, billing_api::Currency::USD, billing_api::Currency::USD, 100);
  EXPECT_EQ(converted.currencyId(), billing_api::Currency::USD);
  EXPECT_EQ(converted.amount().value(), 100);

  // The conversion failed: the provider's fee in its own currency.
  const FundsOrZero unconverted = BillingService::getDepositFeeOf(psp, billing_api::Currency::USD, billing_api::Currency::USD, std::nullopt);
  EXPECT_EQ(unconverted.currencyId(), billing_api::Currency::UAH);
  EXPECT_EQ(unconverted.amount().value(), 4100);

  // An entry in another currency than the base one: never converted.
  const FundsOrZero otherEntry = BillingService::getDepositFeeOf(psp, billing_api::Currency::UAH, billing_api::Currency::USD, 100);
  EXPECT_EQ(otherEntry.currencyId(), billing_api::Currency::UAH);
  EXPECT_EQ(otherEntry.amount().value(), 4100);
}

TEST(CashierPsps, FinishedWithdrawalsCountedPerRealMoneyCurrency)
{
  const std::map<billing_api::Currency, std::uint64_t> counts = BillingService::getFinishedWithdrawalsByCurrency({
    withdrawal(billing_api::MoneyType::RealMoney, billing_api::Currency::USD),
    withdrawal(billing_api::MoneyType::RealMoney, billing_api::Currency::USD),
    withdrawal(billing_api::MoneyType::RealMoney, billing_api::Currency::UAH),
    withdrawal(billing_api::MoneyType::PlayMoney, billing_api::Currency::USD),
  });

  EXPECT_EQ(counts.size(), 2U);
  EXPECT_EQ(counts.at(billing_api::Currency::USD), 2U);
  EXPECT_EQ(counts.at(billing_api::Currency::UAH), 1U);
}
