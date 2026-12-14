# Requests from the UnityFinance / Interkassa port

Shared changes UnityFinance (14) and Interkassa (5) need (src/billing/providers/unityfinance/,
src/billing/providers/interkassa/, src/HttpCallbacksPostUnityfinanceDepositWebhook.cpp,
src/HttpCallbacksPostInterkassaDepositWebhook.cpp). The code is written as if 1 and 2 were merged; it does not
compile without them. 3 is needed for any deposit to work at run time; 4-6 are clean-ups or heads-ups that
change nothing today.

## 1. `boxpp::HttpClientResponse::headers` (needed: UnityFinanceProcessCall.cpp reads it)

- **What** (boxpp, `core/src/boxpp/client/HttpClientResponse.hpp` and `CurlTransport.cpp`):
  ```cpp
  struct HttpClientResponse
  {
    std::int32_t statusCode = 0;
    std::string contentType;
    std::string body;
    /// The response's headers by lower-cased name (the last value of a repeated one).
    std::map<std::string, std::string> headers;
  };
  ```
  filled by CurlTransport through `CURLOPT_HEADERFUNCTION`. Redirects must stay unfollowed (CurlTransport sets
  no `CURLOPT_FOLLOWLOCATION` today, which is right for this call).
- **Why**: UnityFinance's "process" call answers 302 Found and the page to send the player to is its
  `Location` header (UnityFinancePp.cpp:483-524); without headers no UnityFinance deposit can start. Marked
  `TODO(boxpp)` at the read. Lower-casing the names also fixes today's case-sensitive lookup of "location"
  (bug 6, marked "review — changed").

## 2. `BillingPlayerProfile.traffic_country_code` (needed: InterkassaIntegration.cpp reads it)

- **What** (`protocol/spec/models/account/BillingPlayerProfile.yaml`, and the account_service endpoint behind
  it):
  ```yaml
  traffic_country_code: optional<string> # the traffic country's ISO 3166-1 alpha-2 letters (today's PlayerData::getTrafficCountryCode)
  ```
- **Why**: Interkassa's payout picks the checkout by the player's traffic country as lower-cased letters
  (`geos` in the settings, InterkassaP2PPp.cpp:425-488); the profile has only the country's numeric id
  (`traffic_country_id`) and the registration country's letters, which is another country. Marked
  `TODO(account_service)` at the read. (The SCI form's names and phone use the profile's `first_name`,
  `second_name` and `phone`, which another port already added.)

## 3. Hints rows for Interkassa and UnityFinance (needed at run time)

- **What**: `db/billing/migrations/20261215000002_providers.sql` seeds `payment_provider` rows 5 and 14 but no
  `hints_per_currency_per_payment_provider` rows for them. Both `requestDeposit`s refuse every deposit (as
  today) unless the provider's hints list its deposit currency: UAH (980) for Interkassa, EUR (978) for
  UnityFinance. Today's rows (currency ids mapped to ISO numbers, D7):

  | provider, currency | deposit min / max / default, hints | withdrawal steps, max, default, hints | Source |
  | --- | --- | --- | --- |
  | 5 (InterKassa), 840 USD | 800 / 78800 / 800, `[800,1000,1500,2000,2500,5000]` | `[2000]`, 50000, 2000, `[2000,3000,4000,5000,10000,20000]` | V1.211:27, V1.245:28, V1.247:5-7, V1.250:1-3 |
  | 5 (InterKassa), 980 UAH | 30000 / 2999900 / 0, `[0]` | `[0]`, 0, 0, `[0]` | V1.249:6 |
  | 14 (UnityFinance), 978 EUR | 100 / 100000 / 100, `[100,200,500,1000,2000,5000]` | `[0]`, 0, 0, `[]` | V1.283:18 |
  | 14 (UnityFinance), 840 USD | 200 / 110000 / 200, `[200,500,1000,2500,5000,10000,20000,25000,30000,40000,50000,60000,70000,80000,90000,100000]` | `[0]`, 0, 0, `[]` | V1.283:19 |

  Check them against a production dump before the data move.
- **Why**: the deposit-currency rows are what makes today's "currency supported" check pass
  (InterkassaP2PPp.cpp:107-118, UnityFinancePp.cpp:95-106); the USD rows are the cashier's limits.

## 4. One form reader for the decode-then-split webhooks (clean-up)

- **What**: move `billing::providers::interkassa::decodedBodyForm` (src/billing/providers/interkassa/
  DecodedBodyForm) into `billing/transport/FormEncoding` (Kvitum's request 3 names it
  `decodeThenSplitForm(body)`); UnityFinance, Interkassa and Kvitum call it.
- **Why**: today's `split_query(uri::decode(body))` (DepositAPI.cpp:1121, 1251, 1490) is one quirk; UnityFinance
  already includes Interkassa's copy, Kvitum has its own.

## 5. Settings blocks in `config/billing.example.json` (clean-up)

- **What**: `providers.interkassa` and `providers.unity_finance` example blocks (placeholders only, never real
  values): the fields of `InterkassaSettings` / `UnityFinanceSettings`
  (protocol/spec/models/providers/<dir>/). Both providers are archived, so leaving them out (they then refuse
  every payment, D15) is also right.

## 6. Heads-up for boxpp / cmake: provider enums in sub-folders (no change needed for these two providers)

Two limits of the generators meet PORTING_GUIDE.md's folders (`enums/providers/<p>/`, `models/providers/<p>/`);
`scripts/check-spec.sh` catches neither (it generates every enum into one flat folder, and an enum it can't
find just becomes an unqualified type name):

- **A model in `models/providers/<p>/` can't have an enum field at all**, even a top-level one such as
  `Currency`: `find_enum_spec` (tools/boxpp_codegen/spec/enums.py) looks for the enum only in
  `<model dir>/../enums`, `<model dir>/enums` and `<model dir>/../../enums`, which from three levels down is
  `models/enums`; the generated header then names `Currency` unqualified and doesn't compile (found by a
  syntax-only compile of InterkassaPurse with the generated headers). Look one more level up, or search from
  the spec root.
- **An enum in `enums/providers/<p>/` isn't on the include path** a generated model uses: models include an
  enum as `"<Enum>.hpp"`, found through `generated/cpp/enums` (in `_PROTOCOL_INCLUDE_DIRS`), but not its
  sub-folders. Add the enum sub-folders as the models' are (`_MODEL_SUBDIR_INCLUDES`).
- **Why it matters**: other providers' models in `models/providers/` with enum fields won't compile.
  UnityFinance's and Interkassa's models carry the provider's words and currencies as strings, and the code
  reads them through the enums (`invoiceStatusOf`, `paymentMethodOf`, `InterkassaApiStatus`, `purseFor`).

## Not asked (decided here, say if you disagree)

- The test-mode webhooks: today, in test builds only, a webhook with `is_test=true` was checked with the key
  `DummySecretKey` and the checkout `DummyCheckoutId`. Here both webhooks use the configured key and checkout
  always (as HANDOVER S5 decided for Kvitum); the deposits' `is_test` (no provider call, `DummyRedirectUrl`) is
  kept behind `allow_test_mode`.
- Interkassa's declined payout: today's code wrote a decline row, a refund and a junk payment method and then
  answered an error, which made its caller roll everything back. Here nothing is written and the approval
  fails with ProviderFailed; the net effect is the same.
