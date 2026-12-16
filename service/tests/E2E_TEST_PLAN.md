# End-to-End Test Plan for the boxpp Service Runtime

## Overview
This document outlines the comprehensive end-to-end testing strategy for the boxpp service runtime (`service/`, `boxpp::service`) and services built on top of it (e.g., a sample `wallet_service`).

## Testing Objectives
1. Verify core service lifecycle (initialization, startup, shutdown)
2. Validate HTTP routing and endpoint handling
3. Test authentication mechanisms (JWT, API Key)
4. Verify database connection pool functionality
5. Test Redis client connectivity and operations
6. Validate request/response serialization (JSON, Protobuf, Multipart)
7. Test error handling and crash recovery
8. Verify logging infrastructure
9. Test concurrent request handling
10. Validate settings loading and validation

## Test Infrastructure

### Test Framework
- **Primary**: Google Test (GTest) for C++ unit and integration tests
- **HTTP Client**: libcurl or cpp-httplib for making actual HTTP requests
- **Process Management**: Test harness to start/stop service processes
- **Database**: Test database schema with fixtures
- **Redis**: Test Redis instance (or mock)

### Test Environment Setup
```
service/tests/
├── CMakeLists.txt                    # Test build configuration
├── fixtures/                         # Test data and configuration
│   ├── test_settings.json           # Service configuration for tests
│   ├── test_db_schema.sql           # Database schema for tests
│   └── test_data.sql                # Sample test data
├── utils/                            # Test utilities
│   ├── TestServiceRunner.hpp        # Helper to start/stop service
│   ├── HttpClient.hpp               # HTTP client wrapper
│   ├── JwtGenerator.hpp             # JWT token generation for tests
│   └── DatabaseFixture.hpp          # Database setup/teardown
└── e2e/                              # End-to-end test suites
    ├── ServiceLifecycleTests.cpp    # Service startup/shutdown tests
    ├── HttpRoutingTests.cpp         # Endpoint routing tests
    ├── AuthenticationTests.cpp      # JWT and API key tests
    ├── DatabaseTests.cpp            # MySQL connection pool tests
    ├── RedisTests.cpp               # Redis client tests
    ├── SerializationTests.cpp       # JSON/Protobuf/Multipart tests
    ├── ErrorHandlingTests.cpp       # Error scenarios and recovery
    ├── ConcurrencyTests.cpp         # Multi-threaded request tests
    └── SettingsTests.cpp            # Settings loading and validation
```

## Test Categories

### 1. Service Lifecycle Tests
**File**: `ServiceLifecycleTests.cpp`

**Test Cases**:
- `ServiceStartsSuccessfully`: Service starts on configured port
- `ServiceRespondsToHealthCheck`: `/health` endpoint returns 200 OK
- `ServiceHandlesGracefulShutdown`: SIGTERM triggers clean shutdown
- `ServiceRestartsAfterCrash`: Crash handler creates dump, service can restart
- `ServiceHandlesMultipleStartStopCycles`: Start/stop multiple times without leaks
- `ServiceFailsWithInvalidSettings`: Invalid settings.json causes startup failure
- `ServiceInitializesLogger`: Logs written to configured folder
- `ServiceInitializesCrashHandler`: Crash dumps folder created

**Dependencies**: TestServiceRunner, test_settings.json

---

### 2. HTTP Routing Tests
**File**: `HttpRoutingTests.cpp`

**Test Cases**:
- `GetHealthEndpointReturns200`: GET /health returns "OK"
- `PostBalanceEndpointExists`: POST /balance route registered
- `GetMultipartEndpointExists`: POST /balance/multipart route registered
- `PrivateBalanceEndpointExists`: POST /balance on the internal server route registered
- `UnknownEndpointReturns404`: POST /unknown returns 404
- `WrongMethodReturns405`: GET /balance returns 405 Method Not Allowed
- `RouteRegistrationMacrosWork`: BOXPP_HTTP registers each endpoint on its server, method and path
- `AllEndpointsListedInSpec`: All endpoints in BalanceService.yaml are routable

**Dependencies**: HttpClient, TestServiceRunner

---

### 3. Authentication Tests
**File**: `AuthenticationTests.cpp`

**Test Cases**:

**JWT Authentication**:
- `JwtValidTokenAllowsAccess`: Valid JWT on POST /balance returns 200
- `JwtMissingTokenReturns401`: No Authorization header returns 401
- `JwtExpiredTokenReturns401`: Expired JWT returns 401
- `JwtInvalidSignatureReturns401`: Token with wrong signature returns 401
- `JwtMalformedTokenReturns401`: Invalid JWT format returns 401
- `JwtValidTokenInMultipart`: Valid JWT on POST /balance/multipart returns 200

**API Key Authentication**:
- `ApiKeyValidKeyAllowsAccess`: Valid x-api-key on POST /balance on the internal server returns 200
- `ApiKeyMissingKeyReturns401`: No x-api-key header returns 401
- `ApiKeyInvalidKeyReturns401`: Wrong API key returns 401
- `ApiKeyEmptyKeyReturns401`: Empty API key header returns 401

**Authorization Header Variations**:
- `JwtBearerPrefixHandled`: "Bearer <token>" format works
- `JwtNoPrefixHandled`: Token without "Bearer" prefix works (if supported)

**Dependencies**: JwtGenerator, HttpClient, AuthSettings from test_settings.json

---

### 4. Database Tests
**File**: `DatabaseTests.cpp`

**Test Cases**:

**Connection Pool**:
- `ConnectionPoolEstablished`: Pool creates configured number of connections
- `AcquireConnectionReturnsValid`: acquireConnection() returns working connection
- `ReleaseConnectionReturnsToPool`: Connection returned to pool after use
- `ConcurrentAcquisitions`: Multiple threads can acquire connections simultaneously
- `AcquisitionWaitsWhenPoolExhausted`: Blocks when all connections in use
- `ConnectionGuardAutoReleases`: MysqlConnectionGuard RAII releases on scope exit
- `ConnectionGuardMoveable`: Move constructor/assignment work correctly
- `PoolSizeConfigurable`: pool_size from settings.json respected

**Database Operations**:
- `ExecuteSelectQuery`: Execute simple SELECT query and get results
- `ExecutePreparedStatement`: Prepared statements work with sqlpp11
- `TransactionCommit`: Transaction commits successfully
- `TransactionRollback`: Transaction rolls back on error
- `ConnectionHealthCheck`: SELECT 1 works on acquired connection

**Error Handling**:
- `InvalidCredentialsFail`: Wrong DB password causes connection failure
- `DatabaseNotFoundFails`: Non-existent database causes failure
- `QuerySyntaxErrorHandled`: Malformed SQL returns error without crash
- `DisconnectWhileInUseSafe`: Disconnect with active connections handled

**Dependencies**: DatabaseFixture, test_db_schema.sql, DbSettings

---

### 5. Redis Tests
**File**: `RedisTests.cpp`

**Test Cases**:

**Connection**:
- `RedisConnectSucceeds`: Client connects to Redis server
- `RedisDisconnectSucceeds`: Client disconnects cleanly
- `RedisReconnectAfterFailure`: Client can reconnect after disconnect
- `RedisInvalidHostFails`: Connection fails with wrong host
- `RedisWrongPortFails`: Connection fails with wrong port
- `RedisPasswordProtectedWorks`: Connection with password succeeds

**Operations**:
- `RedisSetAndGet`: SET and GET operations work
- `RedisDeleteKey`: DEL operation removes key
- `RedisExistsKey`: EXISTS returns correct result
- `RedisExpireKey`: EXPIRE sets TTL correctly
- `RedisTtl`: TTL command returns remaining time
- `RedisIncrDecr`: INCR and DECR operations work
- `RedisLpushLpop`: List operations work
- `RedisHsetHget`: Hash operations work

**Pool Behavior** (if pool implemented for Redis):
- `RedisPoolSizeConfigurable`: pool_size from settings respected
- `ConcurrentRedisOperations`: Multiple threads can use Redis

**Dependencies**: RedisSettings from test_settings.json, Redis test instance

---

### 6. Serialization Tests
**File**: `SerializationTests.cpp`

**Test Cases**:

**JSON Serialization**:
- `JsonRequestDeserialization`: Parse GetBalanceRequest from JSON body
- `JsonResponseSerialization`: Serialize Balance to JSON response
- `JsonValidationFailsOnMissingFields`: Required fields missing returns 400
- `JsonValidationFailsOnWrongTypes`: Type mismatch returns 400
- `JsonHeadersDeserialization`: Parse GetBalanceHeaders from HTTP headers

**Protobuf Serialization**:
- `ProtobufRequestDeserialization`: Parse GetBalanceRequest from protobuf bytes
- `ProtobufResponseSerialization`: Serialize Balance to protobuf bytes
- `ProtobufInvalidDataReturns400`: Malformed protobuf returns 400
- `ProtobufContentTypeCorrect`: Content-Type: application/x-protobuf set

**Multipart Form Data**:
- `MultipartFormParsing`: Parse Balance from multipart/form-data
- `MultipartWithQuery`: Query parameters extracted alongside multipart data
- `MultipartWithHeaders`: Headers extracted alongside multipart data
- `MultipartInvalidBoundaryReturns400`: Malformed multipart returns 400
- `MultipartMissingPartsReturns400`: Required parts missing returns 400

**NlohmannJsonReader/Writer**:
- `NlohmannJsonReaderParsesValid`: NlohmannJsonReader parses valid JSON
- `NlohmannJsonWriterGeneratesValid`: NlohmannJsonWriter produces valid JSON

**Dependencies**: HttpClient, Sample models (Balance, GetBalanceRequest)

---

### 7. Error Handling Tests
**File**: `ErrorHandlingTests.cpp`

**Test Cases**:

**HTTP Errors**:
- `MalformedJsonReturns400`: Invalid JSON body returns 400 Bad Request
- `MissingRequiredFieldReturns400`: Validator catches missing fields
- `InvalidFieldTypeReturns400`: Validator catches type mismatches
- `InvalidHeadersReturn400`: Missing required headers return 400
- `UnauthorizedReturns401`: Missing auth returns 401
- `ForbiddenReturns403`: Invalid auth returns 403 (if used)
- `NotFoundReturns404`: Unknown route returns 404
- `MethodNotAllowedReturns405`: Wrong HTTP method returns 405
- `InternalServerErrorReturns500`: Unhandled exception returns 500

**Service Errors**:
- `DatabaseConnectionLossHandled`: Service handles DB disconnect gracefully
- `RedisConnectionLossHandled`: Service handles Redis disconnect gracefully
- `OutOfMemoryHandled`: Large request doesn't crash service
- `TimeoutHandled`: Long-running request times out correctly

**Crash Recovery**:
- `CrashHandlerGeneratesDump`: Segfault triggers crash dump creation
- `CrashDumpContainsStackTrace`: Crash dump has useful debugging info
- `ServiceRestartableAfterCrash`: Service can restart after crash

**Dependencies**: TestServiceRunner, HttpClient, crash_dumps_folder

---

### 8. Concurrency Tests
**File**: `ConcurrencyTests.cpp`

**Test Cases**:

**Concurrent Requests**:
- `MultipleSimultaneousRequests`: 100 concurrent GET /health requests succeed
- `ConcurrentPostRequests`: 50 concurrent POST /balance requests succeed
- `NoRequestInterleavingErrors`: Responses match requests in concurrent scenario
- `ThreadPoolHandlesLoad`: Service thread pool (4 threads) handles concurrent load

**Connection Pool Concurrency**:
- `ConcurrentDatabaseAcquisitions`: 20 threads acquire/release connections
- `NoConnectionLeaks`: All connections returned to pool after concurrent use
- `PoolSaturationHandled`: Requests block/queue when pool exhausted
- `NoDeadlocks`: Concurrent operations don't deadlock

**Race Conditions**:
- `NoRaceInRouteRegistration`: Routes registered correctly in multi-threaded startup
- `LoggingThreadSafe`: Concurrent logging doesn't corrupt logs
- `SettingsReadOnlyThreadSafe`: Reading settings from multiple threads safe

**Load Testing**:
- `SustainedLoadHandled`: 1000 requests/second for 10 seconds handled
- `GradualLoadIncrease`: Service scales with increasing concurrent users
- `MemoryStableUnderLoad`: No memory leaks during sustained load

**Dependencies**: HttpClient (multi-threaded), TestServiceRunner

---

### 9. Settings Tests
**File**: `SettingsTests.cpp`

**Test Cases**:

**Settings Loading**:
- `ValidSettingsLoadSuccessfully`: test_settings.json loads without error
- `InvalidJsonFails`: Malformed JSON returns parse error
- `MissingRequiredFieldFails`: Required field missing causes validation error
- `WrongTypeFieldFails`: Wrong data type causes validation error
- `NestedSettingsLoad`: Settings.base, Settings.auth, etc. load correctly
- `SettingsValidatorWorks`: Generated validator catches all issues

**Settings Access**:
- `BaseSettingsAccessible`: settings->base() returns BaseSettings
- `AuthSettingsAccessible`: settings->auth() returns AuthSettings
- `RedisSettingsAccessible`: settings->redis() returns RedisSettings
- `DbSettingsAccessible`: settings->db() returns DbSettings
- `SettingsCPtr`: CPtr (const shared_ptr) pattern works correctly

**Settings Validation**:
- `PortRangeValidated`: Invalid port number rejected
- `PoolSizeValidated`: Zero or negative pool_size rejected
- `RequiredStringsNotEmpty`: Empty required strings rejected
- `EnumValuesValidated`: Invalid enum values rejected (if applicable)

**Dependencies**: Settings.yaml, DbSettings.yaml, test_settings.json

---

## Test Execution Strategy

### Test Phases

**Phase 1: Unit Tests (Fast, No External Dependencies)**
- Settings validation tests
- Serialization tests (JSON/Protobuf parsing/writing)
- RAII wrapper tests (MysqlConnectionGuard)
- Mock-based tests for individual components

**Phase 2: Integration Tests (Requires Test Infrastructure)**
- Database connection pool tests (requires test MySQL)
- Redis client tests (requires test Redis)
- HTTP routing tests (requires running service)
- Authentication tests (requires running service with test JWT keys)

**Phase 3: End-to-End Tests (Full Service Stack)**
- Service lifecycle tests (start/stop/restart)
- Concurrent request handling
- Error recovery scenarios
- Load testing

### Test Data Management

**Database Fixtures**:
```sql
-- test_db_schema.sql
CREATE TABLE IF NOT EXISTS test_balances (
  id INT PRIMARY KEY AUTO_INCREMENT,
  user_id BIGINT NOT NULL,
  currency INT NOT NULL,
  available BIGINT NOT NULL,
  in_play BIGINT NOT NULL,
  created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

-- test_data.sql
INSERT INTO test_balances (user_id, currency, available, in_play) VALUES
  (1001, 840, 10000, 500),
  (1002, 840, 5000, 0),
  (1003, 978, 50000, 2000);
```

**Test Settings**:
```json
// fixtures/test_settings.json
{
  "base": {
    "service_name": "wallet_service_test",
    "service_port": 19080,
    "threads_count": 2,
    "crash_dumps_folder": "./build/test_crashes",
    "logs_folder": "./build/test_logs"
  },
  "auth": {
    "jwt_hs512key": "test-secret-key-for-testing-only",
    "jwt_ttl": 3600,
    "api_key": "<test-api-key>"
  },
  "redis": {
    "host": "localhost",
    "port": 6379,
    "password": "",
    "db": 15,
    "pool_size": 3
  },
  "db": {
    "host": "localhost",
    "user": "test_user",
    "password": "test_password",
    "database": "boxpp_test_db",
    "port": 3306,
    "debug_on": true,
    "pool_size": 5
  }
}
```

### Test Utilities

**TestServiceRunner.hpp**:
```cpp
class TestServiceRunner {
public:
  TestServiceRunner(const std::string& settingsPath);
  bool start();
  void stop();
  bool isRunning();
  int getPort();
  std::string getLogs();
private:
  pid_t servicePid_;
  int port_;
  std::string settingsPath_;
};
```

**HttpClient.hpp**:
```cpp
class HttpClient {
public:
  struct Response {
    int statusCode;
    std::string body;
    std::map<std::string, std::string> headers;
  };
  
  Response get(const std::string& url, 
               const std::map<std::string, std::string>& headers = {});
  Response post(const std::string& url, 
                const std::string& body,
                const std::map<std::string, std::string>& headers = {});
  Response postMultipart(const std::string& url,
                         const std::map<std::string, std::string>& parts,
                         const std::map<std::string, std::string>& headers = {});
};
```

**JwtGenerator.hpp**:
```cpp
class JwtGenerator {
public:
  static std::string generateValidToken(const std::string& secret, int ttl = 3600);
  static std::string generateExpiredToken(const std::string& secret);
  static std::string generateInvalidSignatureToken(const std::string& secret);
  static std::string generateMalformedToken();
};
```

**DatabaseFixture.hpp**:
```cpp
class DatabaseFixture : public ::testing::Test {
protected:
  void SetUp() override;
  void TearDown() override;
  std::shared_ptr<MysqlClient> getTestDb();
private:
  std::shared_ptr<MysqlClient> testDb_;
};
```

## Test Metrics and Coverage

### Coverage Goals
- **Line Coverage**: 85%+ for service runtime components
- **Branch Coverage**: 75%+ for critical paths
- **Function Coverage**: 90%+ for public APIs

### Test Execution Metrics
- **Test Execution Time**: All tests < 5 minutes
- **Fast Tests** (Phase 1): < 10 seconds
- **Integration Tests** (Phase 2): < 2 minutes
- **E2E Tests** (Phase 3): < 3 minutes

### Success Criteria
- All test cases pass consistently (no flaky tests)
- No memory leaks detected (valgrind clean)
- No data races detected (thread sanitizer clean)
- Service handles 1000 req/s in load tests
- Startup time < 2 seconds
- Shutdown time < 1 second

## CI/CD Integration

### Pre-commit Hooks
- Run fast unit tests (Phase 1)
- Check test compilation

### Pull Request Pipeline
1. Build all test targets
2. Run Phase 1 tests (unit)
3. Run Phase 2 tests (integration) with test DB/Redis
4. Run Phase 3 tests (e2e) with full service

### Nightly Pipeline
- Run full test suite with extended timeout
- Run load/stress tests
- Generate coverage reports
- Run memory leak detection (valgrind)
- Run thread sanitizer checks

## Test Maintenance

### Adding New Tests
1. Identify test category (lifecycle, routing, auth, etc.)
2. Add test case to appropriate file
3. Update this document with test case description
4. Add required fixtures/utilities
5. Update CMakeLists.txt if new files added

### Debugging ServiceErrors
- Check service logs in ./build/test_logs/
- Check crash dumps in ./build/test_crashes/
- Enable DbSettings debug_on for SQL query logging
- Use GDB with test binary for segfaults

### Test Isolation
- Each test should be independent
- Use fresh database fixtures per test class
- Clean up Redis keys between tests
- Use unique ports for concurrent test runners

## Open Questions / Decisions Needed

1. **Mock vs Real Dependencies**: Should we mock MySQL/Redis or use real test instances?
   - Recommendation: Use real instances in CI, provide mock option for local dev

2. **Load Test Targets**: What are the performance requirements?
   - Recommendation: Start with 1000 req/s, adjust based on production needs

3. **Test Database Schema**: Should tests use production schema or simplified version?
   - Recommendation: Use simplified schema initially, expand as needed

4. **JWT Library**: Which library for JWT generation in tests?
   - Recommendation: Use same library as production auth (jwt-cpp or similar)

5. **Test Parallelization**: Should tests run in parallel?
   - Recommendation: Yes, use unique ports and DB instances per test suite

6. **Test Data Persistence**: Keep test DB between runs or recreate?
   - Recommendation: Recreate for consistency, cache schema creation

## Next Steps

1. Review and approve this test plan
2. Implement test infrastructure (TestServiceRunner, HttpClient, etc.)
3. Set up test database and Redis instances
4. Implement Phase 1 tests (unit tests)
5. Implement Phase 2 tests (integration tests)
6. Implement Phase 3 tests (e2e tests)
7. Integrate with CI/CD pipeline
8. Document test execution instructions
