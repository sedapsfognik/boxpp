# boxpp Service Folder Structure

This document describes the canonical folder layout for boxpp-based HTTP services and the shared service runtime. All concrete services (e.g. `wallet_service`, `orders_service`) should follow this structure.

## Service runtime layout

Shared HTTP and routing primitives live in the boxpp service runtime, under
`service/include/boxpp/service/` (included as `<boxpp/service/X.hpp>`):

- `service/include/boxpp/service/`
  - `HttpService.hpp` – common Pistache HTTP service base class
  - `BaseService.hpp` – base service with lifecycle hooks (onInit/onShutdown)
  - `ServiceLifecycle.hpp` – crash handler, logger, and signal handling
  - `HttpRoutes.hpp` – HTTP route registration macros/helpers (plus
    `WsRoutes.hpp`, `RmqRoutes.hpp`, `ChronRoutes.hpp`, `TgBotRoutes.hpp` for the
    other transports)
  - `JwtAuthorization.hpp` – JWT validation macros
  - `ApiKeyAuthorization.hpp` – API key validation macros
  - `Logger.hpp` – spdlog wrapper with rotating file logging
  - `CrashHandler.hpp` – crash dump generation

A reference **demo_service** lives at `examples/demo_service/`. It uses the
service runtime exactly like a real service and showcases one endpoint per
transport — HTTP (public + API-key), WebSocket, RabbitMQ, chron and the Telegram
bot (command + typed message). Its spec is
`examples/demo_service/protocol/spec/service/DemoService.yaml` plus the
`EchoRequest` / `EchoResponse` / `EchoText` models under
`examples/demo_service/protocol/spec/models/`. Copy an endpoint declaration +
handler from it as the starting point for a new service.

## Top-level service layout

Each service lives in its own top-level directory:

- `<service_name>/`
  - `CMakeLists.txt` – service-specific build configuration
  - `main.cpp` – entrypoint (creates Settings, ServiceLifecycle, and runs the service)
  - `src/` – service implementation sources (lifecycle, handlers, helpers)
    - `Lifecycle.cpp` – implements onInit/onShutdown lifecycle hooks
  - `protocol/` – all boxpp-related models, settings, and service definitions;
    its `CMakeLists.txt` calls `boxpp_generate_protocol()`
    - `spec/`
      - `models/` – YAML schemas for request/response models
      - `settings/` – YAML schemas for service configuration (Settings.yaml)
      - `service/` – service definitions (e.g., WalletService.yaml)
    - `generated/cpp/`
      - `models/` – generated C++ models with validators and Ptr/CPtr aliases
      - `settings/` – generated Settings class with configuration loading
      - `service/` – generated service interface and endpoint headers

### File naming (SourceFile format)

All hand-written C++ sources and headers in services must use **SourceFile**
format for their names: PascalCase with no separators. Examples:

- `WalletService.cpp`, `WalletService.hpp`
- `OrdersService.cpp`, `OrdersService.hpp`
- `GetBalanceRequestHandler.cpp`

Generated files (from boxpp or protoc) may follow their own naming
conventions, but hand-written code in services should always use
SourceFile-style names for consistency.

## protocol layout per service

Under each service, there is a `protocol` folder with two main subfolders:

- `protocol/models/` – request/response models and validators
- `protocol/service/` – service interfaces and transport-specific bindings

Both `models` and `service` have `spec` and `generated` subfolders:

- `spec/` – hand-written specifications (YAML, .service files, etc.)
- `generated/` – code generated from the corresponding `spec/` subtree

The `generated` subtree mirrors the structure of `spec` 1:1: every file or
subfolder under `spec` has a corresponding artifact under `generated`.

## Example: wallet_service

A fully-populated `wallet_service` project looks like this:

```text
wallet_service
  -- protocol
  ---- spec
  ------ models
  -------- requests
  ---------- GetBalanceRequest.yaml
  -------- Funds.yaml
  -------- Balance.yaml
  ------ settings
  -------- Settings.yaml
  ------ service
  -------- WalletService.yaml    # service endpoints and routes
  ---- generated/cpp
  ------ models
  -------- requests
  ---------- GetBalanceRequest.hpp          # Model with Ptr/CPtr aliases
  ---------- GetBalanceRequestValidator.hpp
  ---------- GetBalanceRequestValidator.cpp
  -------- Funds.hpp                        # Model with Ptr/CPtr aliases
  -------- FundsValidator.hpp
  -------- FundsValidator.cpp
  -------- Balance.hpp                      # Model with Ptr/CPtr aliases
  -------- BalanceValidator.hpp
  -------- BalanceValidator.cpp
  -------- Balance.pb.cc
  -------- Balance.pb.h
  -------- Balance.proto
  ------ settings
  -------- Settings.hpp                     # Settings with Ptr/CPtr aliases
  -------- SettingsValidator.hpp
  -------- SettingsValidator.cpp
  ------ service
  -------- WalletService.hpp                # Service interface (uses Settings::CPtr)
  -------- WalletService.cpp                # Service constructor
  -------- endpoints/                       # Per-endpoint headers
  ---------- PostBalance.hpp
  ---------- GetHealth.hpp
  -------- ProtobufBindings.hpp
  -- src
  ---- Lifecycle.cpp                        # onInit/onShutdown implementations
  ---- PostBalance.cpp                      # Handler implementations
  ---- GetHealth.cpp
  -- Settings.json                          # Runtime configuration
  -- main.cpp
  -- CMakeLists.txt
```

### Models

- `protocol/spec/models/` contains YAML schemas describing models and requests
  (e.g. `Balance.yaml`, `Funds.yaml`, `requests/GetBalanceRequest.yaml`).
- `protocol/generated/cpp/models/` contains all artifacts generated from those specs:
  - C++ model wrappers and validators (e.g. `Balance.hpp`,
    `BalanceValidator.hpp/.cpp`, `GetBalanceRequest.hpp`, etc.).
  - **Smart pointer type aliases**: Each generated model includes:
    - `using Ptr = std::shared_ptr<ModelName>;`
    - `using CPtr = std::shared_ptr<const ModelName>;`
  - Protobuf schema and compiled sources for on-the-wire formats
    (e.g. `Balance.proto`, `Balance.pb.h`, `Balance.pb.cc`).

Example model usage:
```cpp
// Create a model
Balance::Ptr balance = std::make_shared<Balance>();
balance->set_amount(100.0);

// Pass as const to functions
void processBalance(Balance::CPtr balance) {
  // Read-only access
  auto amount = balance->amount();
}
```

### Settings

- `protocol/spec/settings/` contains YAML schemas for service configuration
  (e.g. `Settings.yaml` with fields like `service_port`, `db_host`, `jwt_hs512key`).
- `protocol/generated/cpp/settings/` contains generated Settings class:
  - `Settings.hpp` – Settings class with Ptr/CPtr aliases and JSON/YAML loading
  - `SettingsValidator.hpp/.cpp` – Validator for settings validation

Settings are created as `Settings::CPtr` (const shared_ptr) and passed throughout the service:

```cpp
// In main.cpp
auto settings = std::make_shared<Settings>();
settings->read<boxpp::NlohmannJsonReader>(settingsJson);

// Service constructor takes Settings::CPtr
auto service = std::make_unique<WalletService>(settings);
```

**Convention:** Settings should be treated as immutable after loading. Always use
`Settings::CPtr` (const shared_ptr) to enforce read-only access throughout the service.

### Service

- `protocol/spec/service/` contains higher-level service definitions
  (e.g. `WalletService.yaml` with endpoint definitions and authorization).
- `protocol/generated/cpp/service/` contains artifacts generated from the service
  specs, for example:
  - `WalletService.hpp` – service interface inheriting from BaseService, using Settings::CPtr
  - `WalletService.cpp` – service constructor and route setup
  - `endpoints/` – per-endpoint headers with authorization checks
  - `ProtobufBindings.hpp` – bindings between boxpp models and Protobuf types.

Concrete service implementation files (e.g., `src/Lifecycle.cpp`, `src/PostBalance.cpp`)
implement the handler methods and lifecycle hooks declared in the generated interface.

#### Service Architecture

Services follow a layered architecture:

1. **HttpServiceBase** – Pistache HTTP server wrapper with routing
2. **BaseService** – Adds lifecycle hooks (onInit/onShutdown) and Settings management
3. **[YourService]** – Generated service interface with endpoint handlers
4. **Implementation** – Your code in `src/` implementing handlers and lifecycle

Example service class:
```cpp
// Generated in protocol/generated/cpp/service/WalletService.hpp
class WalletService : public HttpServiceBase, public boxpp::BaseService {
 public:
  explicit WalletService(Settings::CPtr settings);
  
  Settings::CPtr getSettings() const { return settings_; }
  
  // Handler methods
  void handleGetBalance(const GetBalanceHeaders&, const GetBalanceRequest&,
                        Pistache::Http::ResponseWriter response);
  
 protected:
  // Lifecycle hooks (implement in src/Lifecycle.cpp)
  bool onInit() override;
  void onShutdown() override;
  
 private:
  Settings::CPtr settings_;
};
```

#### Lifecycle Hooks

Services implement two lifecycle hooks in `src/Lifecycle.cpp`:

- **onInit()** – Called before starting the HTTP server. Initialize resources, start
  background threads, etc. Return `true` on success, `false` to abort startup.
  
- **onShutdown()** – Called when service is shutting down (SIGINT, SIGTERM, or error).
  Clean up resources, stop background threads, close connections.

Example:
```cpp
// src/Lifecycle.cpp
#include "generated/cpp/service/WalletService.hpp"

bool WalletService::onInit() {
  spdlog::info("Initializing Wallet Service on port {}", settings_->service_port());
  HttpServiceBase::init(settings_->threads_count());
  HttpServiceBase::start();
  return true;
}

void WalletService::onShutdown() {
  spdlog::info("Shutting down Wallet Service");
  HttpServiceBase::shutdown();
}
```

#### Authorization

Endpoints can specify authorization requirements using the `authorization:` field:

```yaml
post/balance:
  operationId: handleGetBalance
  parameters:
    - application/x-protobuf: GetBalanceRequest
  responses:
    "200":
      application/x-protobuf: Balance
  authorization:
    type: jwt
```

Supported authorization types:
- `jwt` – Validates JWT token in `Authorization: Bearer <token>` header using `settings->jwt_hs512key()`
- `api_key` – Validates API key in `X-API-Key` header using `settings->api_key()`
- (omit field) – No authorization required

The authorization check is automatically injected in generated endpoint headers and
receives the service's `Settings::CPtr` for accessing keys.

#### Service spec format

Service `.yaml` files (e.g., `WalletService.yaml`) are **Swagger-inspired**, but simplified
for boxpp codegen:

- **Models live in `protocol/spec/models`**, not in `definitions:` blocks inside
  the service spec. Service specs reference models by name via `$ref:
  "#/definitions/ModelName"` or array shorthands (see below).
- **Default content type** is `application/json` for both request bodies and
  responses. You **omit** the explicit Swagger-style blocks:

  ```yaml
  consumes:
    - application/json
  produces:
    - application/json
  ```

  and only add `produces` / `consumes` when using a non-JSON media type
  (for example `text/plain` or `multipart/form-data`).

- **Response model shorthand**:

  Instead of the verbose Swagger form

  ```yaml
  responses:
    "200":
      description: "successful operation"
      schema:
        $ref: "#/definitions/CreateOrderResponse"
  ```

  the boxpp service spec accepts the compact form

  ```yaml
  responses:
    "200":
      description: "successful operation"
      type: CreateOrderResponse
  ```

  Arrays are just regular types as well, so you can write:

  ```yaml
  responses:
    "200":
      description: "successful operation"
      type: array<UserProfilesResponse>
  ```

  These are only syntactic shortcuts; they are interpreted equivalently by
  the boxpp service generator when inferring response models (for
  `array<Model>` it infers `Model`).

- **Body parameter shorthand**:

  Instead of the verbose Swagger body parameter

  ```yaml
  parameters:
    - in: body
      name: body
      schema:
        $ref: "#/definitions/EventsNames"
  ```

  you can use the compact boxpp form

  ```yaml
  parameters:
    - body: EventsNames
  ```

  The generator treats `body: EventsNames` as a request body containing the
  `EventsNames` model and wires it into the generated handler signature.

  For array bodies, you can use:

  ```yaml
  parameters:
    - body: array<UserNicknames>
  ```

  **Convention:** body parameter descriptions live on the model definition,
  not in the service spec. Do not add `description:` under a `body:`
  parameter; use `description` fields inside the corresponding model YAML
  instead. `description:` is still encouraged for non-body parameters
  (query, header, path).

  **Convention:** body parameters are required by default. Do **not** specify
  `required: true` under a `body:` parameter; only add `required: false` if
  you explicitly need an optional body (rare).

- **Header parameter convention**:

  Headers can be specified in the parameters section:

  ```yaml
  parameters:
    - header: X-Request-Id
      type: uuid
  ```

  **Convention:** header parameters are treated as **required by default** in
  boxpp format. To make a header optional, explicitly set `required: false`:

  ```yaml
  parameters:
    - header: X-Optional-Header
      type: string
      required: false
  ```

## Service Initialization (main.cpp)

A typical service `main.cpp` follows this pattern:

```cpp
#include "generated/cpp/service/WalletService.hpp"
#include "generated/cpp/settings/Settings.hpp"
#include <boxpp/service/ServiceLifecycle.hpp>
#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>

int main(int argc, char* argv[]) {
  // 1. Load settings
  std::string settingsPath = argc > 1 ? argv[1] : "Settings.json";
  std::ifstream settingsFile(settingsPath);
  std::string settingsJson((std::istreambuf_iterator<char>(settingsFile)),
                           std::istreambuf_iterator<char>());
  
  auto settings = std::make_shared<Settings>();
  auto readError = settings->read<boxpp::NlohmannJsonReader>(settingsJson);
  if (readError) {
    std::cerr << "Error parsing settings: " << *readError << std::endl;
    return 1;
  }
  
  // 2. Initialize ServiceLifecycle (crash handler, logger, signal handling)
  boxpp::ServiceLifecycle lifecycle(
    settings->crash_dumps_folder(),
    settings->logs_folder()
  );
  
  // 3. Create and start service
  auto service = std::make_unique<WalletService>(settings);
  
  // BaseService::start() calls onInit(), starts HTTP server, waits for signals
  int exitCode = service->start();
  
  return exitCode;
}
```

Key points:
- Settings are loaded first and created as `std::shared_ptr<Settings>`
- ServiceLifecycle sets up crash dumps, rotating logs, and signal handlers
- Service takes `Settings::CPtr` in constructor
- `BaseService::start()` orchestrates: onInit() → run server → onShutdown()
- Signal handlers (SIGINT, SIGTERM) trigger graceful shutdown

## Type Aliases Convention

All generated models and settings include smart pointer type aliases:

```cpp
class ModelName {
public:
    using Ptr = std::shared_ptr<ModelName>;
    using CPtr = std::shared_ptr<const ModelName>;
    // ...
};
```

**Usage guidelines:**
- Use `ModelName::Ptr` for mutable shared ownership
- Use `ModelName::CPtr` for read-only shared access (preferred for Settings)
- Settings should always be `Settings::CPtr` after initialization
- Models can use either depending on mutability needs

This provides clean, consistent smart pointer usage across the codebase.