# A service's settings are one generated model (proposal)

Status: **implemented** (PR #19). Where the implementation differs from the text below:

- A resource's key is `<name>_<kind>`, its accessor in snake case (`public_http`, `billing_postgres`,
  `events_rmq`, `live_ws`, `main_tg_bot`), not the bare name: the demo declares `public` and `admin` both as
  HTTP and WebSocket servers, and `public` is a C++ keyword (the field's getter).
- The per-kind models keep their names (`HttpSettings`, `DbSettings` for MySQL and PostgreSQL, `RmqSettings`,
  …), without `name:`.
- The generated model has no file: it is read from the service spec at `<Service>.yaml#settings`
  (`tools/boxpp_codegen/spec/settings.py`), and `boxpp service-settings <spec>` writes its C++.

## The problem

Today a service's settings are checked in two steps, and the constructor needs a special type to prove
both ran:

```cpp
const boxpp::ValueResult<BillingService::ValidSettings> valid = BillingService::validate(settings.model);
const auto service = std::make_unique<BillingService>(*valid.value);
```

1. The settings JSON is read into boxpp's generic `Settings` model: arrays of named entries per resource
   kind (`"postgres": [{"name": "billing", …}]`) plus a `service` section.
2. `validate()` then checks what the generic model can't: that every resource the spec declares has an
   entry and nothing else does (`BaseService::settingsProblems`), and reads the `service` section into the
   spec's `settings:` model. Only then may the service be built (`ValidSettings`).

A typo (`"name": "biling"`) is a well-formed generic model; only step 2 catches it.

## The proposal: the model alone proves the settings are clean

1. **boxpp generates a settings model from each spec's `resources:`**: `base` plus one *required* field
   per declared resource, typed by its kind; the field's name is the resource's name, so entries carry no
   `name:`:

   ```yaml
   # generated from BillingService.yaml's resources:
   name: BillingServiceSettingsBase
   properties:
     base: BaseSettings
     public: HttpServerSettings       # resources.http
     admin: HttpServerSettings
     callbacks: HttpServerSettings
     billing: PostgresSettings        # resources.postgres
     events: RabbitMqSettings         # resources.rabbitmq
   ```

2. **The service's own settings derive from it** (a service with none uses the generated model as is):

   ```yaml
   name: BillingSettings
   type: BillingServiceSettingsBase
   properties:
     ledger_admin: ClientSettings
     exchange_rates: ClientSettings
     withdrawal_remainder: …
   ```

3. **The settings JSON is flat**: resources are keys, not arrays of named entries; no `service` section.

   ```json
   {"base": {…}, "public": {"port": 9280, "api_key": "…"}, "admin": {…}, "callbacks": {…},
    "billing": {"host": "…", "port": 5432, …}, "events": {…},
    "ledger_admin": {"base_url": "…", "api_key": "…", "timeout": 5000}, "withdrawal_remainder": …}
   ```

4. **`main` reads one model; the constructor takes it:**

   ```cpp
   const auto settings = BillingSettingsValidator::create<boxpp::NlohmannJsonReader>(json);
   if (!settings.ok()) { /* print settings.error, exit */ }
   const auto service = std::make_unique<BillingService>(*settings.model);   // BillingService(const BillingSettings&)
   ```

   A missing or misspelt resource is a missing required field: the model, valid by construction, is the
   proof. Settings models refuse unknown keys, so a leftover entry is an error too.

5. **`BaseService` builds each resource from its typed field** instead of looking names up in arrays;
   `getSettings()` returns the whole typed model (`getSettings().billing()`, `getSettings().ledger_admin()`), the
   resource accessors (`getBillingPostgres()`, …) stay.

6. **What goes**: `validate()`, `ValidSettings`, `settingsProblems`, the name matching
   (`checkResourceNames`, `DeclaredResources` where only it used them), the `service` section,
   `serviceSettings()`.

7. **Everything that writes settings JSON moves to the flat shape**: the three services' example configs,
   the Terraform modules that generate settings (the local environment, `service/infra/`, and the
   ledger's DigitalOcean deployment), the docs.

8. Built and verified on all three services in Docker, one PR.

## Costs and risks

- The settings JSON format changes for every service: the ledger's staging deployment must ship the new
  image and the new settings together.
- Strict settings models (unknown keys refused) are new for boxpp's readers: a generator option, used for
  settings only.
