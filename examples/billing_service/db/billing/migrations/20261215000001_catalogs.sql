-- The catalogs, seeded from the spec's YAML enums (billing's own and the ledger's Currency and MoneyType):
-- every enum column is a foreign key to one of them, so no value list lives in SQL. A new enum value is a
-- new migration that inserts it (generated the same way: docs/HANDOVER.md, "Catalogs").

-- migrate:up
INSERT INTO currency (id, code) VALUES
  (32, 'ARS'),
  (398, 'KZT'),
  (826, 'GBP'),
  (840, 'USD'),
  (860, 'UZS'),
  (978, 'EUR'),
  (980, 'UAH'),
  (986, 'BRL'),
  (2001, 'TournamentChip'),
  (2002, 'PlayMoneyChip'),
  (2003, 'CastaCoin'),
  (2004, 'USDT');

INSERT INTO money_type (id, code) VALUES
  (1, 'RealMoney'),
  (2, 'PlayMoney'),
  (3, 'TournamentMoney'),
  (4, 'TournamentChips'),
  (5, 'Token'),
  (1001, 'Allowance'),
  (1002, 'BonusSlot'),
  (1003, 'RakePointsRealMoney'),
  (1004, 'RakePointsPlayMoney'),
  (1005, 'RakePointsTournamentMoney'),
  (1006, 'RakePointsTournamentChips'),
  (1007, 'RakePointsToken');

INSERT INTO transaction_type (id, code) VALUES
  (0, 'Invalid'),
  (1, 'DepositRequestedByPlayer'),
  (2, 'DepositRequestedByPlayerFailed'),
  (3, 'DepositLinkGeneratedByPaymentProvider'),
  (4, 'DepositLinkGenerationByPaymentProviderFailed'),
  (5, 'DepositWebhookApprovedByPaymentProvider'),
  (6, 'DepositWebhookQueuedByPaymentProvider'),
  (7, 'DepositWebhookDeclinedByPaymentProvider'),
  (8, 'DepositCurrencyConversionFailed'),
  (9, 'WithdrawalRequestedByPlayer'),
  (10, 'WithdrawalRequestedByPlayerFailed'),
  (11, 'WithdrawalApprovedByPrm'),
  (12, 'WithdrawalDeclinedByPrm'),
  (13, 'WithdrawalCancelledByPlayer'),
  (14, 'WithdrawalRequestApprovedByPaymentProvider'),
  (15, 'WithdrawalRequestDeclinedByPaymentProvider'),
  (16, 'WithdrawalWebhookApprovedByPaymentProvider'),
  (17, 'WithdrawalWebhookDeclinedByPaymentProvider'),
  (18, 'WithdrawalConversionToPaymentProviderCurrencyFailed'),
  (19, 'WithdrawalConversionFromPaymentProviderCurrencyFailed'),
  (21, 'WithdrawalWebhookQueuedByPaymentProvider'),
  (22, 'WithdrawalRequestApprovalPeriodExpired'),
  (28, 'DepositLinkExpired'),
  (29, 'WithdrawalCancelledByPrm'),
  (30, 'DepositWebhookAwaitFiatSent'),
  (31, 'DepositWebhookAwaitFiatReceived'),
  (32, 'DepositWebhookDispute'),
  (42, 'InstantFixedDepositBonus'),
  (55, 'WithdrawalWebhookExpiredByPaymentProvider'),
  (56, 'DepositRefundedByPrmPersonMismatch'),
  (57, 'DepositRefundedByPrmNonVerifiedCard'),
  (58, 'DepositRefundedByPrmNonVerifiedAccount'),
  (60, 'DepositWebhookAuthPending'),
  (61, 'DepositWebhookAuthorized'),
  (62, 'DepositWebhookRefundPending'),
  (63, 'DepositWebhookRefunded'),
  (64, 'DepositWebhookRefundedPartially'),
  (65, 'DepositWebhookRefundFailed'),
  (66, 'WithdrawalApprovedByRiskManager'),
  (67, 'WithdrawalRejectedByRiskManager'),
  (68, 'WithdrawalCancelledByRiskManager');

INSERT INTO payment_resolution (id, code) VALUES
  (0, 'Invalid'),
  (1, 'InsufficientFunds'),
  (2, 'InvalidCvv'),
  (3, 'CardExpired'),
  (4, 'InvalidExpireDate'),
  (5, 'InvalidCard'),
  (6, 'InvalidPan'),
  (7, 'InvalidCardType'),
  (8, 'IssuerDecline'),
  (9, 'DeclinedError'),
  (10, 'GeneralDecline'),
  (11, 'LimitViolation'),
  (12, 'CardUsageFrequencyLimitViolation'),
  (13, 'Timeout'),
  (14, 'ClientAuthFailed'),
  (15, 'CardVerificationFailed'),
  (16, 'ProcessingError'),
  (17, 'GatewayInternalError'),
  (18, 'ProviderError'),
  (19, 'ProviderFatalError'),
  (20, 'IssuerUnavailable'),
  (21, 'FatalIssuerUnavailable'),
  (22, 'InvalidAmount'),
  (23, 'InvalidCredentials'),
  (24, 'InvalidRequest'),
  (25, 'PinTriesLimitWasReached'),
  (26, 'CardRestricted'),
  (27, 'CardStatusIsRestrictedForProvider'),
  (28, 'FunctionalityIsNotPermitted'),
  (29, 'InvalidAccount'),
  (30, 'RoutingError'),
  (31, 'ProcessFailed'),
  (32, 'VerifyFailed'),
  (33, 'Expired'),
  (34, 'AuthorizeFailed'),
  (35, 'Ok');

INSERT INTO tax_type (id, code) VALUES
  (0, 'Invalid'),
  (1, 'PersonalIncome'),
  (2, 'MilitaryLevy');

INSERT INTO payment_method_status (id, code) VALUES
  (1, 'Active');

-- migrate:down
DELETE FROM payment_method_status;
DELETE FROM tax_type;
DELETE FROM payment_resolution;
DELETE FROM transaction_type;
DELETE FROM money_type;
DELETE FROM currency;
