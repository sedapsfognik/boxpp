#pragma once

// Billing's business logic: every operation the service can do, one entry point.
//
// The spec generates BillingServiceBase (generated/cpp/service/BillingService/BillingServiceBase.hpp):
// the declared resources (three HTTP servers, the `billing` PostgreSQL pool, the `events` RabbitMQ
// connection), billing's settings (BillingSettings, settings()), the one HTTP transport every client
// shares (clientTransport()) and the routes. This class derives from it and holds everything billing works
// with as members, built in its constructor: the generated clients of the services it calls (the ledger's
// two servers, account_service, the exchange-rate API, each from its ClientSettings in BillingSettings), the
// storage, the ledger, account_service, the exchange rates and the providers' integrations. main()
// constructs it from the settings it validated. Every member is immutable after construction or
// synchronizes itself (the exchange-rate cache): every thread of every transport calls it.
//
// A handler (src/<Endpoint>.cpp) gets it as its first parameter, `BillingService& service`, calls one
// method and answers the result (`return Result::of(service.requestDeposit(query->player_id(), *body));`).
// The methods hand the request to billing's code (src/billing/: deposits/, withdrawals/, psps/, …), which
// takes this service for what it needs, and answer a boxpp::ServiceResult whose failure kind is the status the
// endpoint answers with today (answered(), below). Each operation is defined in its own file,
// src/service/<Operation>.cpp, named after the method (RequestDeposit.cpp); BillingService.cpp holds the
// members, the lifetime and what the operations share.

#include "billing/ledger/LedgerPort.hpp"
#include "billing/ledger/LedgerVerdicts.hpp"
#include "billing/money/Exchange.hpp"
#include "billing/players/PlayerDirectory.hpp"
#include "generated/cpp/boxpp/Delivery.hpp"
#include "generated/cpp/boxpp/OutboxCallData.hpp"
#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/clients/AccountServiceApiPrivateClient.hpp"
#include "generated/cpp/clients/ExchangeRateApiApiClient.hpp"
#include "generated/cpp/clients/LedgerServiceAdminClient.hpp"
#include "generated/cpp/clients/LedgerServiceAdminSender.hpp"
#include "generated/cpp/clients/LedgerServicePublicClient.hpp"
#include "generated/cpp/enums/DepositErrorCode.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/models/BillingHealth.hpp"
#include "generated/cpp/models/CardMasks.hpp"
#include "generated/cpp/models/CardValidated.hpp"
#include "generated/cpp/models/CashierPsps.hpp"
#include "generated/cpp/models/DepositStarted.hpp"
#include "generated/cpp/models/ExchangeRateAnswer.hpp"
#include "generated/cpp/models/FundsOrZero.hpp"
#include "generated/cpp/models/GlobalLimits.hpp"
#include "generated/cpp/models/InadmissibleMethod.hpp"
#include "generated/cpp/models/MoneyConfig.hpp"
#include "generated/cpp/models/NetDeposit.hpp"
#include "generated/cpp/models/PaymentAccounts.hpp"
#include "generated/cpp/models/PspAnswer.hpp"
#include "generated/cpp/models/PspRef.hpp"
#include "generated/cpp/models/PspsInfo.hpp"
#include "generated/cpp/models/ReceiptRef.hpp"
#include "generated/cpp/models/TerminalDecision.hpp"
#include "generated/cpp/models/TransactionPage.hpp"
#include "generated/cpp/models/TransactionReport.hpp"
#include "generated/cpp/models/TransactionView.hpp"
#include "generated/cpp/models/WithdrawalHints.hpp"
#include "generated/cpp/models/WithdrawalMethod.hpp"
#include "generated/cpp/models/WithdrawalStarted.hpp"
#include "generated/cpp/models/WithdrawalsStarted.hpp"
#include "generated/cpp/models/account/BillingPlayerProfile.hpp"
#include "generated/cpp/models/account/LimitCheckAnswer.hpp"
#include "generated/cpp/models/core/DepositLimitVerdict.hpp"
#include "generated/cpp/models/events/BalanceUpdated.hpp"
#include "generated/cpp/models/requests/CardValidation.hpp"
#include "generated/cpp/models/requests/DepositApproveByPrm.hpp"
#include "generated/cpp/models/requests/DepositRequest.hpp"
#include "generated/cpp/models/requests/ExchangeRateQuery.hpp"
#include "generated/cpp/models/requests/NetDepositQuery.hpp"
#include "generated/cpp/models/requests/PspCreate.hpp"
#include "generated/cpp/models/requests/PspUpdate.hpp"
#include "generated/cpp/models/requests/TransactionSearch.hpp"
#include "generated/cpp/models/requests/WithdrawalApprove.hpp"
#include "generated/cpp/models/requests/WithdrawalCancelByPlayer.hpp"
#include "generated/cpp/models/requests/WithdrawalDecision.hpp"
#include "generated/cpp/models/requests/WithdrawalHintsRequest.hpp"
#include "generated/cpp/models/requests/WithdrawalRequest.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestV1.hpp"
#include "generated/cpp/models/requests/WithdrawalRiskReview.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/KycCardData.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodData.hpp"
#include "generated/cpp/models/storage/PspData.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"
#include "generated/cpp/models/withdrawals/GlobalWindowUsage.hpp"
#include "generated/cpp/models/withdrawals/ReviewComment.hpp"
#include "generated/cpp/models/withdrawals/WithdrawalLimitVerdict.hpp"
#include "generated/cpp/service/BillingService/BillingServiceBase.hpp"
#include "generated/cpp/types/FiscalReceiptId.hpp"
#include "generated/cpp/types/PaymentTransactionRowId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PlayerPaymentMethodId.hpp"
#include "psps/PspIntegration.hpp"
#include "storage/BillingStorage.hpp"

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/http/HttpRequest.hpp>
#include <boxpp/service/outbox/Outbox.hpp>
#include <boxpp/types/Uuid.hpp>

#include <string_view>

class BillingService final : public BillingServiceBase
{
public:
  explicit BillingService(const BillingSettings& settings) noexcept;
  BillingService(const BillingService&)            = delete;
  BillingService& operator=(const BillingService&) = delete;
  ~BillingService() noexcept override;

  // --- What billing's code works with ------------------------------------------------------------

  /// The only door to billing's data (on the `billing` pool).
  const billing::BillingStorage& getStorage() const noexcept;
  const billing::ledger::LedgerPort& getLedger() const noexcept;
  const billing::PlayerDirectory& getPlayers() const noexcept;
  billing::money::Exchange& getExchange() noexcept;
  /// The provider's integration; nullptr for a provider billing has none for (1-4, retired before it).
  billing::PspIntegration* getIntegration(billing_api::PspId psp) const noexcept;
  /// Every provider's integration, for the steps that dispatch to one (the withdrawal approvals).
  const billing::PspIntegrations& getIntegrations() const noexcept;

  // --- The player's (public server) --------------------------------------------------------------

  boxpp::ServiceResult<BillingHealth> getHealth() noexcept;
  boxpp::ServiceResult<DepositStarted> requestDeposit(const billing_api::PlayerId& player, const DepositRequest& request) noexcept;
  /// The request as the deposit's first row keeps it (RequestDeposit.cpp; pure; today: the body verbatim, DA:387).
  /// TODO(billing): review — changed from today: the card number is kept masked (first 6 + last 4), not in full
  /// (bug B26).
  static std::string getKeptRequest(const DepositRequest& request) noexcept;
  /// A status row of the deposit as today's core writes it: the requested funds, the provider, the kept request and
  /// what went wrong, if anything (RequestDeposit.cpp; pure).
  static boxpp::ServiceResult<NewPaymentTransactionData> getDepositRowOf(const billing_api::PlayerId& player,
                                                                         const DepositRequest& request,
                                                                         const boxpp::Uuid& uuid,
                                                                         billing_api::TransactionType type,
                                                                         const std::string& kept,
                                                                         const std::optional<std::string>& response) noexcept;
  /// Today's three Payplace providers take the player's KYC data instead of the request (RequestDeposit.cpp; pure).
  static bool needsKyc(billing_api::PspId psp) noexcept;
  /// Only the external providers tell the player's apps a deposit started (RequestDeposit.cpp; pure).
  static bool notifiesStart(billing_api::PspId psp) noexcept;
  /// The limit that decides a deposit request (RequestDeposit.cpp; pure; today's checkLimits, BC:2708-2775): the
  /// traffic minimum from the profile, the provider's bounds from its hints row, account_service's answer and the
  /// global limits over the player's deposit rows up to `now`.
  static DepositLimitVerdict getDepositLimitVerdict(const BillingSettings& settings,
                                                    const DepositRequest& request,
                                                    const BillingPlayerProfile& profile,
                                                    const LimitCheckAnswer& account,
                                                    const std::optional<PspHintsData>& hints,
                                                    const std::vector<PaymentTransactionData>& depositRows,
                                                    std::chrono::system_clock::time_point now) noexcept;
  boxpp::ServiceResult<CashierPsps> getCashierPsps(const billing_api::PlayerId& player) noexcept;
  /// The cashier's decision (CashierPsps.cpp; pure): one entry per visible hints row of a provider in the
  /// catalog, none for a player without a deposit limit; a hints row of an unknown provider is Internal.
  /// `feesInBase` holds the providers' deposit fees converted to the base currency (a missing one is shown
  /// unconverted); `finishedWithdrawals` the player's approved withdrawals, counted per real-money currency.
  static boxpp::ServiceResult<CashierPsps> getCashierEntries(const BillingPlayerProfile& profile,
                                                             const std::vector<PspHintsData>& visible,
                                                             const std::vector<PspData>& catalog,
                                                             const std::vector<PaymentTransactionData>& finishedWithdrawals,
                                                             billing_api::Currency base,
                                                             const std::map<billing_api::PspId, std::int64_t>& feesInBase,
                                                             std::uint32_t maxDepositHints) noexcept;
  /// A provider's fixed deposit fee as the cashier shows it (pure): converted to the base currency when the
  /// entry's currency is the base one and the conversion worked (`feeInBase`), else in the provider's currency.
  static FundsOrZero
  getDepositFeeOf(const PspData& psp, billing_api::Currency entryCurrency, billing_api::Currency base, const std::optional<std::int64_t>& feeInBase) noexcept;
  /// How many withdrawals finished per real-money currency (pure; PD:1175-1193).
  static std::map<billing_api::Currency, std::uint64_t> getFinishedWithdrawalsByCurrency(const std::vector<PaymentTransactionData>& rows) noexcept;
  boxpp::ServiceResult<NetDeposit> getNetDeposit(const NetDepositQuery& query) noexcept;
  /// The sum of a player's approved deposits and paid withdrawals in a money config, and the first and last of
  /// their times, absent without any (NetDeposit.cpp; pure). TODO(billing): withdrawals are added, not
  /// subtracted: the value is the volume, not the net (bug B24, GE:1300-1310); kept.
  static NetDeposit getNetDepositOf(const std::vector<PaymentTransactionData>& rows, const NetDepositQuery& query) noexcept;
  boxpp::ServiceResult<TransactionView> getTransaction(const boxpp::Uuid& uuid) noexcept;
  /// The payment at its latest row that isn't an InstantFixedDepositBonus, with the Payplace failure reason
  /// (Transaction.cpp; pure); NotFound when it has none.
  static boxpp::ServiceResult<TransactionView> getTransactionOf(const boxpp::Uuid& uuid,
                                                                const std::vector<PaymentTransactionData>& historyOldestFirst) noexcept;
  boxpp::ServiceResult<TransactionPage> getTransactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept;
  /// A page of the player's payments at their latest status, newest first (10 by default, at most `limitMax`),
  /// the time bounds on each payment's first row, the statuses on its latest (Transactions.cpp; pure).
  static TransactionPage getTransactionPage(const std::vector<PaymentTransactionData>& rows,
                                            const TransactionSearch& search,
                                            const std::optional<std::chrono::system_clock::time_point>& from,
                                            const std::optional<std::chrono::system_clock::time_point>& to,
                                            std::uint32_t limitMax) noexcept;
  boxpp::ServiceResult<TransactionReport> getFormattedTransactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept;
  /// A report asked for more than `limitMax` rows is a BadRequest (FormattedTransactions.cpp; pure).
  static std::optional<boxpp::ServiceError> getReportLimitRefusal(const TransactionSearch& search, std::uint32_t limitMax) noexcept;
  /// The same page as getTransactionPage, as CSV (FormattedTransactions.cpp; pure).
  static TransactionReport getTransactionReport(const std::vector<PaymentTransactionData>& rows,
                                                const TransactionSearch& search,
                                                const std::optional<std::chrono::system_clock::time_point>& from,
                                                const std::optional<std::chrono::system_clock::time_point>& to,
                                                std::uint32_t limitMax) noexcept;
  boxpp::ServiceResult<ReceiptRef> getReceiptId(const boxpp::Uuid& uuid) noexcept;
  /// The payment's fiscal receipt id (ReceiptId.cpp; pure): NotFound "Resource not found" for no row, "Receipt
  /// not found" for a payment without a receipt.
  static boxpp::ServiceResult<ReceiptRef> getReceiptRef(const std::vector<PaymentTransactionData>& history) noexcept;
  boxpp::ServiceResult<CardMasks> getCardMasks(const billing_api::PlayerId& player) noexcept;
  /// The player's KYC card masks, the one of their latest approved deposit (the first of
  /// `approvedNewestFirst`) first (CardMasks.cpp; pure).
  static CardMasks getCardMasksOf(const std::vector<KycCardData>& cards, const std::vector<PaymentTransactionData>& approvedNewestFirst) noexcept;
  boxpp::ServiceResult<PaymentAccounts> getPaymentAccounts(const billing_api::PlayerId& player) noexcept;
  /// The saved methods as the player sees them (PaymentAccounts.cpp; pure; PPM:223-246, DA:1009-1040): those with
  /// an account, oldest first; PayplaceIban's under `ibans`, masked (it stores the full IBAN), every other
  /// provider's under `cards` as stored.
  static PaymentAccounts getPaymentAccountsOf(const std::vector<PlayerPaymentMethodData>& methods) noexcept;
  boxpp::ServiceResult<CardValidated> validateCard(const billing_api::PlayerId& player, const CardValidation& validation) noexcept;
  /// A 16-digit card number's mask, first 6 + "+" + last 4; std::nullopt for any other card number
  /// (ValidateCard.cpp; pure; DA:911-922).
  static std::optional<std::string> getCardMask(const std::string& cardNumber) noexcept;
  /// Why a card isn't validated (ValidateCard.cpp; pure): another provider than GumBallPay, or a card number
  /// without a mask, a BadRequest with the DepositErrorCode.
  static std::optional<boxpp::ServiceError> getCardValidationRefusal(const CardValidation& validation) noexcept;
  /// When the card was verified: the oldest KYC card with its mask, else `now`, in microseconds since the epoch
  /// as today (ValidateCard.cpp; pure).
  static CardValidated
  getCardValidated(const CardValidation& validation, const std::vector<KycCardData>& cardsOldestFirst, std::chrono::system_clock::time_point now) noexcept;
  boxpp::ServiceResult<ExchangeRateAnswer> getExchangeRate(const ExchangeRateQuery& query) noexcept;
  /// Why a rate isn't asked for (ExchangeRate.cpp; pure): the same currency twice is a BadRequest.
  static std::optional<boxpp::ServiceError> getExchangeRefusal(const ExchangeRateQuery& query) noexcept;
  /// The answer from the rate the exchange gave (ExchangeRate.cpp; pure): a rate that failed or isn't a rate is a
  /// BadRequest naming both currencies.
  static boxpp::ServiceResult<ExchangeRateAnswer> getExchangeRateAnswer(const ExchangeRateQuery& query, const boxpp::ServiceResult<double>& rate) noexcept;
  boxpp::ServiceResult<GlobalLimits> getGlobalLimits() noexcept;
  boxpp::ServiceResult<WithdrawalStarted> requestWithdrawal(const billing_api::PlayerId& player, const WithdrawalRequest& request) noexcept;
  /// Whether the provider pays out to an IBAN rather than a card (RequestWithdrawal.cpp; pure; today's
  /// PspTools::usesIbanRequisite).
  static bool usesIbanRequisite(billing_api::PspId psp) noexcept;
  /// The request as the first row keeps it, its requisites resolved: the payout reads only this
  /// (RequestWithdrawal.cpp; pure).
  static boxpp::ServiceResult<WithdrawalRequest>
  getWithdrawalRequestToKeep(const WithdrawalRequest& request, const std::string& cardNumber, const std::string& iban) noexcept;
  boxpp::ServiceResult<WithdrawalsStarted> requestWithdrawalLegacy(const billing_api::PlayerId& player, const WithdrawalRequestV1& request) noexcept;
  boxpp::ServiceResult<WithdrawalHints> getWithdrawalHints(const billing_api::PlayerId& player, const WithdrawalHintsRequest& request) noexcept;
  boxpp::ServiceResult<void> cancelWithdrawalByPlayer(const billing_api::PlayerId& player, const WithdrawalCancelByPlayer& request) noexcept;
  /// The row a player's cancel acts on (CancelWithdrawalByPlayer.cpp; pure): the payment's latest withdrawal row of
  /// the player, which must still be the request; a BadRequest otherwise.
  static boxpp::ServiceResult<PaymentTransactionData> getPlayerCancellableRow(const billing_api::PlayerId& player,
                                                                              const std::vector<PaymentTransactionData>& history) noexcept;

  // --- Staff and services (admin server) ---------------------------------------------------------

  boxpp::ServiceResult<void> approveDepositByPrm(const DepositApproveByPrm& approval) noexcept;
  /// The comment a PRM approval writes: the Telegram user's, else the request's (ApproveDepositByPrm.cpp; pure).
  static std::string getApprovalComment(const DepositApproveByPrm& approval) noexcept;
  /// Why a deposit isn't approved by PRM (ApproveDepositByPrm.cpp; pure): no such payment, or a provider other than
  /// Payplace card and IBAN (DA:1955-1960), a BadRequest.
  static std::optional<boxpp::ServiceError> getPrmApprovalRefusal(const boxpp::Uuid& uuid, const std::optional<PaymentTransactionData>& latest) noexcept;
  boxpp::ServiceResult<DepositStarted> requestDepositByStaff(const billing_api::PlayerId& player, const DepositRequest& request) noexcept;
  boxpp::ServiceResult<PspRef> addPsp(const PspCreate& psp) noexcept;
  /// Why a provider isn't added (AddPsp.cpp; pure): one with its id exists, a BadRequest.
  static std::optional<boxpp::ServiceError> addPspRefusal(const PspCreate& psp, const std::optional<PspData>& existing) noexcept;
  boxpp::ServiceResult<PspRef> updatePsp(const PspUpdate& update) noexcept;
  /// Why a provider isn't updated (UpdatePsp.cpp; pure): none, or none with a hints row, is a BadRequest ("no such
  /// payment provider"); an archived one Internal.
  static std::optional<boxpp::ServiceError> updatePspRefusal(const std::optional<PspData>& existing, const std::vector<PspHintsData>& hints) noexcept;
  boxpp::ServiceResult<PspsInfo> getPspsInfo() noexcept;
  /// Every provider the exposure rule applies to, one item per hints row, archived ones included (PspsInfo.cpp;
  /// pure). `hintsByPsp` holds the hints rows of those providers.
  static PspsInfo getPspsInfoOf(const std::vector<PspData>& catalog, const std::map<billing_api::PspId, std::vector<PspHintsData>>& hintsByPsp) noexcept;
  boxpp::ServiceResult<void> setReceipt(const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept;
  boxpp::ServiceResult<PspAnswer> riskReview(const WithdrawalRiskReview& review) noexcept;
  boxpp::ServiceResult<PspAnswer> approveWithdrawal(const WithdrawalApprove& approval) noexcept;
  boxpp::ServiceResult<PspAnswer> approveWithdrawalLegacy(const WithdrawalApprove& approval) noexcept;
  boxpp::ServiceResult<TerminalDecision> declineWithdrawal(const WithdrawalDecision& decision) noexcept;
  boxpp::ServiceResult<void> cancelWithdrawalByPrm(const WithdrawalDecision& decision) noexcept;

  // --- The providers' webhooks (callbacks server; Test's and Internal's on admin) ----------------

  /// The integration of `psp` receives the request as received (its signature
  /// first, then the webhook). No integration for `psp` is a bug in the handler (503).
  boxpp::ServiceResult<void> depositWebhook(billing_api::PspId psp, const boxpp::HttpRequest& request) noexcept;
  boxpp::ServiceResult<void> withdrawalWebhook(billing_api::PspId psp, const boxpp::HttpRequest& request) noexcept;

  // --- The chron jobs and the at-least-once calls -------------------------------------------------

  /// chron/payplace_preauth: Payplace's card holds.
  boxpp::ServiceResult<void> payplacePreauth() noexcept;

  /// A posting the ledger refused (docs/proposals/OUTBOX.md), inside the transaction that records the
  /// refusal: a withdrawal whose hold the ledger refused is closed (billing/withdrawals/RefusedHold). Any
  /// other refusal is left as boxpp logged it: billing allowed something the ledger didn't, a bug or a race
  /// to look at.
  std::optional<boxpp::ServiceError> onRefused(boxpp::SqlTransaction& tx, const boxpp::OutboxCallData& call, const boxpp::Delivery& refusal) noexcept override;

protected:
  bool onInit() noexcept override;
  void onShutdown() noexcept override;

  // --- Small pure helpers of the operations ---
  // ApproveWithdrawalLegacy.cpp
  /// Today's getWithdrawalParameters (WithdrawalAPI.cpp:2502-2528): the original row's player, provider,
  /// method and money; no requisites (account ""). The IP is the approver's.
  static boxpp::ServiceResult<WithdrawalRequest> getLegacyRequestOfRow(const PaymentTransactionData& original,
                                                                       const std::optional<billing_api::IpAddress>& approverIp) noexcept;
  /// Whether a provider's answer is empty (json_t::empty(): null, {} or []).
  static bool isEmptyPspAnswer(const PspAnswer& answer) noexcept;
  // RequestDeposit.cpp
  static bool hasDepositErrorCode(const boxpp::ServiceError& failure, billing_api::DepositErrorCode code) noexcept;
  // RiskReview.cpp
  static PspAnswer getTerminalReviewAnswer() noexcept;
  static ReviewComment noReviewComment() noexcept;
  // ValidateCard.cpp
  static bool allDigits(std::string_view text) noexcept;
  static std::int64_t getMicrosecondsSinceEpoch(std::chrono::system_clock::time_point time) noexcept;
  // WithdrawalHints.cpp
  static InadmissibleMethod getInadmissibleMethod(const WithdrawalMethod& method, const WithdrawalLimitVerdict& verdict) noexcept;

private:
  /// How an endpoint answers a failure today (account_service's statuses, which the port keeps): a fold
  /// turns the failure's kind into the kind boxpp answers with that status (boxpp::errorStatus), its
  /// message and code unchanged.
  using Fold = boxpp::ServiceError (*)(const boxpp::ServiceError& failure);

  /// 400 or 503, most endpoints: BadRequest, NotFound and BadGateway answer 400 (BadRequest); Unavailable
  /// and Internal 503 (Unavailable).
  static boxpp::ServiceError as400Or503(const boxpp::ServiceError& failure) noexcept;
  /// The withdrawal approvals: as as400Or503(), but BadGateway (the provider's payout failed) answers 502.
  static boxpp::ServiceError as400Or502Or503(const boxpp::ServiceError& failure) noexcept;
  /// NotFound answers 404, every other kind 503.
  static boxpp::ServiceError as404Or503(const boxpp::ServiceError& failure) noexcept;
  /// Every kind answers 503.
  static boxpp::ServiceError as503(const boxpp::ServiceError& failure) noexcept;
  /// A deposit request, the player's or staff's (RequestDeposit.cpp): `isBot` skips every limit.
  boxpp::ServiceResult<DepositStarted> startDeposit(const billing_api::PlayerId& player, const DepositRequest& request, bool isBot) noexcept;
  /// A provider's reference, the answer of AddPsp and UpdatePsp.
  static PspRef getPspRef(billing_api::PspId id) noexcept;
  // --- The steps of the operations: each takes what it works with, never the service ---
  // ApproveLocked.cpp
  /// The approval after the payment's latest row `latest` (locked by the caller): the transition to
  /// WithdrawalApprovedByPrm, the original request row and the request it keeps, the approval row (the
  /// latest row's amount and fee, `response` as its response), then finalizeWithdrawalApproval. The caller
  /// delivers the postings after its commit.
  static boxpp::ServiceResult<PspAnswer> approveLocked(billing::BillingTx& tx,
                                                       const billing::PlayerDirectory& players,
                                                       const BillingSettings& settings,
                                                       const billing::PspIntegrations& integrations,
                                                       const PaymentTransactionData& latest,
                                                       const std::string& response,
                                                       const std::optional<bool>& failFundsConversion,
                                                       const std::optional<bool>& failWithdrawalPreparation) noexcept;
  // CancelWithdrawal.cpp
  /// Today's cancelWithdrawalImpl (WithdrawalAPI.cpp:2310-2397), shared by the player's, the PRM's and the
  /// Risk Manager's cancel, inside the caller's transaction: reads the withdrawal's original request row
  /// `requestRowId`, locks the payment, checks the transition to `type`, appends the `type` row (the
  /// original's amount and fee, `comment` as its response) with the money back to available (WithdrawalReturned
  /// of the original's amount + fee + country tax, under `reason`) and the BalanceUpdated notice. The
  /// caller delivers the posting after its commit. BadRequest NoRequestedTransactionsToApproveWithdrawalByPrm
  /// when there is no such row; IncorrectPreviousTransactionTypeId when the payment has moved on.
  static boxpp::ServiceResult<PaymentTransactionData> cancelWithdrawal(billing::BillingTx& tx,
                                                                       const BillingSettings& settings,
                                                                       const billing_api::PaymentTransactionRowId& requestRowId,
                                                                       billing_api::TransactionType type,
                                                                       billing_api::UpdateBalanceReason reason,
                                                                       const std::string& comment) noexcept;
  // FinalizeApproval.cpp
  /// Today's finalizeWithdrawalApproval (WithdrawalAPI.cpp:1236-1686): pays an approved withdrawal out,
  /// inside the approval's transaction (the WithdrawalApprovedByPrm row `approval` is written, the payment
  /// locked). Builds the WithdrawalContext from the original request row, the request it keeps (`request`)
  /// and the player's profile (Payplace needs the player's KYC name and document), dispatches on the
  /// original row's provider (requestWithdrawal; approveWithdrawalByPrm for Internal and InternalCrypto)
  /// and writes the BalanceUpdated notice with today's reason for that provider. A failure rolls the whole
  /// approval back, the provider's rows included, as today; the caller delivers the postings after its
  /// commit. The Test provider's flags come from the approval's body.
  static boxpp::ServiceResult<PspAnswer> finalizeWithdrawalApproval(billing::BillingTx& tx,
                                                                    const billing::PlayerDirectory& players,
                                                                    const BillingSettings& settings,
                                                                    const billing::PspIntegrations& integrations,
                                                                    const PaymentTransactionData& approval,
                                                                    const PaymentTransactionData& original,
                                                                    const WithdrawalRequest& request,
                                                                    const std::optional<bool>& failFundsConversion,
                                                                    const std::optional<bool>& failWithdrawalPreparation) noexcept;
  // PlayerWithdrawalMethods.cpp
  /// The deposits a withdrawal of the money config must go back to (MandatoryMethods::getMandatoryMethods
  /// over the player's approved deposits and paid-out withdrawals joined to their payment methods).
  /// TODO(billing): today's query has no ORDER BY although the FIFO depends on it (bug B17); here the rows
  /// go oldest first. Today: WithdrawalAPI.cpp:2614-2620.
  static boxpp::ServiceResult<std::vector<WithdrawalMethod>>
  getMandatoryMethods(billing::BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) noexcept;
  /// Every approved deposit of the player joined to its payment method, each offered for `remaining` of
  /// the money config (the hints' optional methods; duplicates and other money configs included, as
  /// today: bug B18).
  static boxpp::ServiceResult<std::vector<WithdrawalMethod>>
  getDepositMethods(billing::BillingTx& tx, const billing_api::PlayerId& player, const MoneyConfig& moneyConfig, std::int64_t remaining) noexcept;
  // RecordDecline.cpp
  /// Today's finalizeWithdrawalDecline (WithdrawalAPI.cpp:1218-1234), inside the caller's transaction, which
  /// locked the payment and checked the transition: the WithdrawalDeclinedByPrm row after `latest` (its
  /// amount, no fee, `response` as its response) and the WithdrawalWithheld posting of that amount under
  /// `reason`. No BalanceUpdated notice, as today.
  static boxpp::ServiceResult<PaymentTransactionData> recordDecline(billing::BillingTx& tx,
                                                                    const BillingSettings& settings,
                                                                    const PaymentTransactionData& latest,
                                                                    billing_api::UpdateBalanceReason reason,
                                                                    const std::string& response) noexcept;
  // RefusedHold.cpp
  static std::optional<boxpp::ServiceError>
  closeRefusedHold(billing::BillingTx& tx, const BillingSettings& settings, const boxpp::OutboxCallData& call, const boxpp::Delivery& refusal) noexcept;
  // RequestRows.cpp
  static boxpp::ServiceResult<PaymentTransactionData> recordWithdrawalLimitFailure(const billing::BillingStorage& storage,
                                                                                   const BillingSettings& settings,
                                                                                   const billing_api::PlayerId& player,
                                                                                   const MoneyConfig& moneyConfig,
                                                                                   std::int64_t amount,
                                                                                   billing_api::PspId psp,
                                                                                   const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                                                   const std::string& storedRequest,
                                                                                   const std::string& description) noexcept;
  /// A request: the WithdrawalRequestedByPlayer row under `uuid`, its WithdrawalRequested posting (the
  /// amount from available to pending; the ledger refuses it when the player hasn't the money) and the
  /// notice when there is one, in one transaction (today's WithdrawalAPI.cpp:774-798).
  static boxpp::ServiceResult<PaymentTransactionData> recordWithdrawalRequest(const billing::BillingStorage& storage,
                                                                              const BillingSettings& settings,
                                                                              const boxpp::Uuid& uuid,
                                                                              const billing_api::PlayerId& player,
                                                                              const MoneyConfig& moneyConfig,
                                                                              std::int64_t amount,
                                                                              billing_api::PspId psp,
                                                                              const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                                              const std::string& storedRequest,
                                                                              const std::optional<BalanceUpdated::Fields>& notice) noexcept;
  /// After a committed request, whose hold boxpp delivered with the commit: when the ledger refused it (not
  /// enough money) the request is closed already (WithdrawalRequestedByPlayerFailed on its uuid, written by
  /// BillingService::onRefused) and the answer is today's for "not enough money" (Internal; today a 500 from
  /// BalanceController::withdrawalRequestByPlayer, thrown before any row was written). Nothing when the
  /// ledger took it or is unavailable.
  static std::optional<boxpp::ServiceError>
  settleWithdrawalRequest(const billing::BillingStorage& storage, const PaymentTransactionData& requested, std::int64_t available) noexcept;
  // WithdrawalLimits.cpp
  /// The verdict on withdrawing `delta` of `moneyConfig` to `provider` for the player of `profile`, whose
  /// available balance is `available` (the ledger's): Ludoman (account_service), the Mastercard BIN of a
  /// PayplaceCard card, the requisite match of the Payplace payouts, the provider's bounds, the mandatory
  /// remainder of bonus players, the low balance and the global limits, in today's order. `externalId` is
  /// the card or IBAN the payout goes to ("" when the caller has none: the legacy request and the hints).
  static boxpp::ServiceResult<WithdrawalLimitVerdict> checkWithdrawalLimits(const billing::PlayerDirectory& players,
                                                                            const BillingSettings& settings,
                                                                            billing::BillingTx& tx,
                                                                            const BillingPlayerProfile& profile,
                                                                            std::int64_t available,
                                                                            const MoneyConfig& moneyConfig,
                                                                            std::int64_t delta,
                                                                            billing_api::PspId psp,
                                                                            const std::string& externalId) noexcept;
  /// Each configured global withdrawal limit (daily 1 day, weekly 7, monthly 31, in that order) with what
  /// the player was paid out in its window: WithdrawalWebhookApprovedByPaymentProvider rows of the money
  /// config since now − the window.
  static boxpp::ServiceResult<std::vector<GlobalWindowUsage>> getGlobalWithdrawalUsage(const BillingSettings& settings,
                                                                                       billing::BillingTx& tx,
                                                                                       const billing_api::PlayerId& player,
                                                                                       const MoneyConfig& moneyConfig) noexcept;
  // ApproveDepositByPrm.cpp
  /// The approval's notifications, in its transaction (today's handler, DA:1974-1996): the player's balance and
  /// bonuses, and the fiscal receipt but for IBAN. The credited funds are the approved row's (today: the provider's
  /// `delta`, the same funds). TODO(billing): review — changed from today: today they were sent before the commit,
  /// so a rolled-back approval was still announced (bug B11); here they are outbox events, published after it.
  static std::optional<boxpp::ServiceError> announceDepositApproval(
    billing::BillingTx& tx, const BillingSettings& settings, billing_api::PspId psp, const PaymentTransactionData& approved, const PspAnswer& answer) noexcept;
  // ApproveWithdrawalLegacy.cpp
  static boxpp::ServiceResult<PspAnswer> payOutLegacy(billing::BillingTx& tx,
                                                      const billing::PlayerDirectory& players,
                                                      const billing::PspIntegrations& integrations,
                                                      const PaymentTransactionData& approval,
                                                      const PaymentTransactionData& original,
                                                      const WithdrawalApprove& request) noexcept;
  // RequestDeposit.cpp
  static std::optional<boxpp::ServiceError>
  recordDepositRowAlone(const billing::BillingStorage& storage, const BillingSettings& settings, const NewPaymentTransactionData& row) noexcept;
  /// Records a failure row after the request was committed; `answer` is what the request answers either way (a
  /// row that can't be written is logged: the answer is the provider's failure, as today's).
  static boxpp::ServiceError depositFailedAfterRequest(const billing::BillingStorage& storage,
                                                       const BillingSettings& settings,
                                                       const boxpp::ServiceResult<NewPaymentTransactionData>& row,
                                                       const boxpp::Uuid& uuid,
                                                       billing_api::TransactionType type,
                                                       const boxpp::ServiceError& answer) noexcept;
  /// Today's checkLimits for a deposit request (BC:2708-2775), inside the deposit's transaction: the traffic minimum
  /// from the player's profile, the provider's bounds from its hints row, account_service's answer and the global
  /// limits over the player's deposit rows; the verdict that decides (DepositLimits).
  static boxpp::ServiceResult<DepositLimitVerdict> getDepositLimitVerdictIn(billing::BillingTx& tx,
                                                                            const BillingSettings& settings,
                                                                            const billing_api::PlayerId& player,
                                                                            const DepositRequest& request,
                                                                            const BillingPlayerProfile& profile,
                                                                            const LimitCheckAnswer& account,
                                                                            std::chrono::system_clock::time_point now) noexcept;
  /// The request row, or the limit refusal's row (committed either way, as today, DA:351-391).
  static boxpp::ServiceResult<PaymentTransactionData> recordDepositRequest(const billing::BillingStorage& storage,
                                                                           const BillingSettings& settings,
                                                                           const billing_api::PlayerId& player,
                                                                           const DepositRequest& request,
                                                                           const BillingPlayerProfile& profile,
                                                                           const std::optional<LimitCheckAnswer>& account,
                                                                           const boxpp::Uuid& uuid,
                                                                           const std::string& kept) noexcept;
  static boxpp::ServiceResult<std::optional<LimitCheckAnswer>>
  getAccountDepositLimits(const billing::PlayerDirectory& players, const billing_api::PlayerId& player, const DepositRequest& request, bool isBot) noexcept;
  static void notifyDepositStarted(const billing::BillingStorage& storage,
                                   const BillingSettings& settings,
                                   const billing_api::PlayerId& player,
                                   const DepositRequest& request,
                                   const boxpp::Uuid& uuid) noexcept;
  // RequestWithdrawal.cpp
  static boxpp::ServiceResult<std::optional<std::string>>
  getMethodRequisite(const billing::BillingStorage& storage, const billing_api::PlayerId& player, const WithdrawalRequest& request) noexcept;
  // RequestWithdrawalLegacy.cpp
  /// The method the player named for the rest (WithdrawalAPI.cpp:454-474), as a WithdrawalMethod of
  /// `remaining`.
  static boxpp::ServiceResult<WithdrawalMethod> getChosenWithdrawalMethod(const billing::BillingStorage& storage,
                                                                          const billing_api::PlayerId& player,
                                                                          const WithdrawalRequestV1& request,
                                                                          const MoneyConfig& moneyConfig,
                                                                          std::int64_t remaining) noexcept;
  /// The methods the request goes to (WithdrawalAPI.cpp:449-517).
  static boxpp::ServiceResult<std::vector<WithdrawalMethod>> getWithdrawalMethodsFor(const billing::BillingStorage& storage,
                                                                                     const billing_api::PlayerId& player,
                                                                                     const WithdrawalRequestV1& request,
                                                                                     const MoneyConfig& moneyConfig,
                                                                                     std::int64_t amount) noexcept;
  // RiskReview.cpp
  /// The locked latest row of the uuid, or 400 "transaction not found".
  static boxpp::ServiceResult<PaymentTransactionData> getLockedLatestRow(billing::BillingTx& tx, const boxpp::Uuid& uuid) noexcept;
  static boxpp::ServiceResult<PspAnswer> approveReviewed(const billing::BillingStorage& storage,
                                                         const billing::PlayerDirectory& players,
                                                         const BillingSettings& settings,
                                                         const billing::PspIntegrations& integrations,
                                                         const WithdrawalRiskReview& request,
                                                         const std::string& envelope) noexcept;
  static boxpp::ServiceResult<PspAnswer>
  rejectReviewed(const billing::BillingStorage& storage, const BillingSettings& settings, const boxpp::Uuid& uuid, const std::string& envelope) noexcept;
  static boxpp::ServiceResult<PspAnswer>
  cancelReviewed(const billing::BillingStorage& storage, const BillingSettings& settings, const boxpp::Uuid& uuid, const std::string& envelope) noexcept;
  // WithdrawalHints.cpp
  /// Splits `methods` into those the limits allow (returned) and those they refuse (appended to
  /// `inadmissible`); a method with the method id `kept` is always allowed.
  static boxpp::ServiceResult<std::vector<WithdrawalMethod>> getAdmissibleMethods(const billing::PlayerDirectory& players,
                                                                                  const BillingSettings& settings,
                                                                                  billing::BillingTx& tx,
                                                                                  const BillingPlayerProfile& profile,
                                                                                  std::int64_t available,
                                                                                  const MoneyConfig& moneyConfig,
                                                                                  const std::vector<WithdrawalMethod>& methods,
                                                                                  const std::optional<billing_api::PlayerPaymentMethodId>& kept,
                                                                                  std::vector<InadmissibleMethod>& inadmissible) noexcept;
  static boxpp::ServiceResult<WithdrawalHints> getWithdrawalHintsIn(const billing::PlayerDirectory& players,
                                                                    const BillingSettings& settings,
                                                                    billing::BillingTx& tx,
                                                                    const BillingPlayerProfile& profile,
                                                                    std::int64_t available,
                                                                    const MoneyConfig& moneyConfig,
                                                                    std::int64_t amount) noexcept;

  /// Logs the statuses a transaction search asks for that aren't reportable (Transactions, FormattedTransactions).
  static void logDroppedStatuses(const TransactionSearch& search) noexcept;
  /// Every kind answers 400.
  static boxpp::ServiceError as400(const boxpp::ServiceError& failure) noexcept;

  /// The outcome, its failure folded.
  template<typename T>
  static boxpp::ServiceResult<T> answered(const boxpp::ServiceResult<T>& outcome, Fold fold) noexcept;
  /// An operation with no value (std::nullopt: done) as a ServiceResult<void>, its failure folded.
  static boxpp::ServiceResult<void> answered(const std::optional<boxpp::ServiceError>& failed, Fold fold) noexcept;

  // The services billing calls, built from their settings over clientTransport(); first, since the members
  // below keep references to them.
  const billing_api::LedgerServiceAdminClient ledgerAdmin_;
  const billing_api::LedgerServicePublicClient ledgerPublic_;
  const billing_api::AccountServiceApiPrivateClient accountService_;
  const billing_api::ExchangeRateApiApiClient exchangeRates_;
  // The at-least-once calls (docs/proposals/OUTBOX.md): what billing makes of the ledger's 207s, the
  // sender of the postings through ledgerAdmin_, and boxpp's outbox, which delivers them and billing's
  // events after each commit and retries them (BillingSettings' `outbox`).
  const billing::ledger::LedgerVerdicts ledgerVerdicts_;
  const billing_api::LedgerServiceAdminSender ledgerAdminSender_;
  const boxpp::Outbox outbox_;
  billing::BillingStorage storage_;
  billing::ledger::LedgerPort ledger_;
  billing::PlayerDirectory players_;
  billing::money::Exchange exchange_;
  billing::PspIntegrations integrations_;
};

#include "service/BillingService.tpp"
