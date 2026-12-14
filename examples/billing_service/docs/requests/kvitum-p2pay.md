# Requests from the Kvitum / P2Pay port

Shared changes Kvitum (10) and P2Pay (9) need (src/billing/providers/kvitum/, src/billing/providers/p2pay/,
src/HttpCallbacksPostKvitumDepositWebhook.cpp, src/HttpCallbacksPostP2payDepositWebhook.cpp). The code is
written as if 1 were merged; it does not compile without it. 2 is needed for any deposit to work at run
time; 3-5 are clean-ups that change nothing today.

## 1. `storage::latestRowByPspTxId` (needed: P2PayWebhooks.cpp calls it)

- **What**: in `src/billing/storage/PaymentRows.hpp/.cpp`:
  ```cpp
  /// The latest row (any payment, any provider) whose payment_provider_transaction_id is `id`,
  /// std::nullopt when none has it (ORDER BY id DESC LIMIT 1). Not locked: the caller locks the payment
  /// with latestRowLocked(row.uuid()).
  Outcome<std::optional<PaymentTransactionData>> latestRowByPspTxId(BillingTx& tx, const billing_api::PspTxId& id) noexcept;
  ```
  An index on `payment_transaction (payment_provider_transaction_id, id)` would keep it cheap.
- **Why**: P2Pay's webhook names the payment only by P2Pay's own id (`searchRequestId`, the create call's
  `id`, stored on the link row), never by our uuid: today's lookup is
  `WHERE payment_provider_transaction_id = searchRequestId ORDER BY id DESC LIMIT 1`, with no provider
  filter (P2PayPp.cpp:300-314; the missing filter is kept and marked, bug 2). GumBallPay and MonoFop may
  want the same lookup.

## 2. Hints rows for P2Pay and Kvitum (needed at run time)

- **What**: `db/billing/migrations/20261215000002_providers.sql` seeds `payment_provider` rows 9 and 10 but no
  `hints_per_currency_per_payment_provider` rows for them. Both `requestDeposit`s refuse a deposit (as
  today) unless the provider has a hints row in UAH (980). Today's rows:

  | provider, currency | deposit min / max / default, hints | withdrawal steps, max, default, hints | Source |
  | --- | --- | --- | --- |
  | 9 (P2Pay), 840 USD | 1100 / 79000 / 1100, `[1100,1500,2000,3000,5000,10000]` | `[500]`, 39000, 500, `[500,1000,2500,5000,10000]` | V1.211:32, V1.245:32, V1.284:1-3 |
  | 9 (P2Pay), 980 UAH | 50000 / 100000 / 0, `[0]` | as V1.249 sets them | V1.249__add_insufficient_payment_provider_hints.sql:4 |
  | 10 (Kvitum), 840 USD | 900 / 110000 / 900, `[900,1200,1500,2000,2500,5000]` | `[0]`, 0, 500, `[]` | V1.211:33, V1.245:25-35 |
  | 10 (Kvitum), 980 UAH | 20000 / 2999900 / 0, `[0]` | as V1.249 sets them | V1.249:5 |

- **Why**: the UAH rows are what makes today's "UAH supported" check pass (P2PayPp.cpp:96-107,
  KvitumPp.cpp:260-271); the USD rows are the cashier's limits for USD players.

## 3. One form reader for the decode-then-split webhooks (clean-up)

- **What**: `KvitumForm::callbackFields` (src/billing/providers/kvitum/KvitumForm) is the same function as
  Interkassa's `decodedBodyForm` (src/billing/providers/interkassa/DecodedBodyForm, which already asks for
  this): cpprest's `split_query(uri::decode(body))`. One copy in `billing/transport/FormEncoding`
  (`decodeThenSplitForm(body)`), and both providers (and UnityFinance) call it.
- **Why**: one implementation of today's quirk (bug 6 in the Kvitum notes), instead of three.

## 4. One conversion-failure row (clean-up)

- **What**: `KvitumConversionFailure` and `P2PayConversionFailure` are the same function but for the
  provider: today's `depositCurrencyConversionFail` lambda (copied into every provider, Kvitum bug 19). One
  `payments::recordConversionFailure(tx, settings, previous, provider, currency, cents, request, errorText)`
  in `billing/payments/` would replace both (and the other providers' copies). The same goes for each
  provider's "currencies include UAH, then the catalog row" check (`kvitumProvider` / `p2payProvider` in the
  two integrations) and for `pageAmount` / `searchAmount` (ceil(converted / 100.0 + fee / 100.0)).

## 5. Example settings (for whoever owns config/)

`config/billing.example.json` (named in CMakeLists.txt, not in the tree yet) needs `providers.kvitum`
(KvitumSettings) and `providers.p2pay` (P2PaySettings) blocks with placeholder values; without a block the
provider refuses every deposit and webhook. The secrets (`kvitum.secret_key`, `p2pay.merchant_id`) come
from the environment in production; `p2pay.public_key` is P2Pay's PEM (today `POKERCASTA_P2PAY_PUBLIC_KEY`).

## For the deposit flow's owner (no change requested)

- Both integrations return `internal(DepositPreparationFailed, text)` for everything today's code throws
  (no X-Real-Ip when required, no UAH hints row, no settings, a failed P2Pay call), writing no row: the core
  writes `DepositLinkGenerationByPaymentProviderFailed`. A failed conversion writes its own
  `DepositCurrencyConversionFailed` row and returns `internal(DepositCurrencyConversionFailed, text)`.
- The `notifyBalanceUpdated(DepositLinkGenerationByPp)` after a link (DepositAPI.cpp:220-230) is the core's.
- Kvitum is archived (`active = FALSE`), and today's deposit path doesn't check it (Kvitum bug 13): if the
  core starts checking `active`, Kvitum deposits stop, which is a behaviour change to decide on.
