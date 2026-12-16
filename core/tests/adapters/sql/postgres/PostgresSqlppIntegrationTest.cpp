// PostgreSQL round trip of the sqlpp11 adapters against a real server.
//
// Configure the server with environment variables (the suite is skipped when
// BOXPP_TEST_POSTGRES_HOST is not set):
//   BOXPP_TEST_POSTGRES_HOST      e.g. 127.0.0.1
//   BOXPP_TEST_POSTGRES_PORT      default 5432
//   BOXPP_TEST_POSTGRES_USER      default postgres
//   BOXPP_TEST_POSTGRES_PASSWORD  default empty
//   BOXPP_TEST_POSTGRES_DATABASE  default boxpp_test (must exist)
// The tests drop and recreate the table boxpp_it_items in that database.

#include "adapters/sql/SqlppIntegrationTest.hpp"
#include "adapters/sql/SqlppTestEnvironment.hpp"
#include "adapters/sql/SqlppTestTable.hpp"

#include <memory>
#include <optional>
#include <string>

#include <boxpp/adapters/sql/PostgresSqlppResultReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowWriter.hpp>
#include <sqlpp11/postgresql/postgresql.h>

namespace postgres_it
{

// What sqlpp11-ddl2cpp generates for the CREATE TABLE in PostgresDb::recreateTable():
// BIGSERIAL → bigint (PostgreSQL has no unsigned types; the u64 `id` model field
// is read from it with a range check), BOOLEAN → boolean.
BOXPP_IT_COLUMN(Id, "id", id, sqlpp::bigint, sqlpp::tag::must_not_insert, sqlpp::tag::must_not_update)
BOXPP_IT_COLUMN(InsertableId, "id", id, sqlpp::bigint, sqlpp::tag::can_be_null)
BOXPP_IT_COLUMN(Title, "title", title, sqlpp::varchar, sqlpp::tag::require_insert)
BOXPP_IT_COLUMN(Quantity, "quantity", quantity, sqlpp::integer, sqlpp::tag::require_insert)
BOXPP_IT_COLUMN(Price, "price", price, sqlpp::floating_point, sqlpp::tag::require_insert)
BOXPP_IT_COLUMN(Active, "active", active, sqlpp::boolean, sqlpp::tag::require_insert)
BOXPP_IT_COLUMN(Notes, "notes", notes, sqlpp::text, sqlpp::tag::can_be_null)
BOXPP_IT_COLUMN(CreatedAt, "created_at", createdAt, sqlpp::time_point, sqlpp::tag::require_insert)

BOXPP_IT_TABLE(Items, Id, Title, Quantity, Price, Active, Notes, CreatedAt)
BOXPP_IT_TABLE(ItemsExplicitId, InsertableId, Title, Quantity, Price, Active, Notes, CreatedAt)

} // namespace postgres_it

struct PostgresDb
{
  using Connection      = sqlpp::postgresql::connection;
  using RowReader       = boxpp::PostgresSqlppRowReader;
  using ResultReader    = boxpp::PostgresSqlppResultReader;
  using RowWriter       = boxpp::PostgresSqlppRowWriter;
  using Items           = postgres_it::Items;
  using ItemsExplicitId = postgres_it::ItemsExplicitId;

  static std::optional<std::string> skipReason()
  {
    if (sqlpp_it::env("BOXPP_TEST_POSTGRES_HOST").empty())
    {
      return "BOXPP_TEST_POSTGRES_HOST is not set — no PostgreSQL server to test against";
    }

    return std::nullopt;
  }

  static std::unique_ptr<Connection> connect()
  {
    const auto port = sqlpp_it::port("BOXPP_TEST_POSTGRES_PORT", "5432");
    if (!port.has_value())
    {
      ADD_FAILURE() << "BOXPP_TEST_POSTGRES_PORT is not a port number";
      return nullptr;
    }

    const auto config = std::make_shared<sqlpp::postgresql::connection_config>();
    config->host      = sqlpp_it::env("BOXPP_TEST_POSTGRES_HOST");
    config->port      = *port;
    config->user      = sqlpp_it::env("BOXPP_TEST_POSTGRES_USER", "postgres");
    config->password  = sqlpp_it::env("BOXPP_TEST_POSTGRES_PASSWORD");
    config->dbname    = sqlpp_it::env("BOXPP_TEST_POSTGRES_DATABASE", "boxpp_test");
    return std::make_unique<Connection>(config);
  }

  static void recreateTable(Connection& conn)
  {
    conn.execute("DROP TABLE IF EXISTS boxpp_it_items");
    conn.execute(R"(
      CREATE TABLE boxpp_it_items (
        id        BIGSERIAL        PRIMARY KEY,
        title     VARCHAR(255)     NOT NULL,
        quantity  INTEGER          NOT NULL,
        price     DOUBLE PRECISION NOT NULL,
        active    BOOLEAN          NOT NULL,
        notes     TEXT             NULL,
        created_at TIMESTAMPTZ(3)  NOT NULL
      ))");
  }
};

INSTANTIATE_TYPED_TEST_SUITE_P(Postgres, SqlppIntegrationTest, ::testing::Types<PostgresDb>);

// The inserted id comes from INSERT ... RETURNING, so it does not depend on
// how the id is generated — here a sequence that does not follow the
// <table>_id_seq naming SERIAL uses, and that starts at 500.
TEST(PostgresSqlppRowWriterIntegrationTest, InsertReturnsIdFromAnySequence)
{
  if (const auto reason = PostgresDb::skipReason())
  {
    GTEST_SKIP() << *reason;
  }

  const auto conn = PostgresDb::connect();
  conn->execute("DROP TABLE IF EXISTS boxpp_it_items");
  conn->execute("DROP SEQUENCE IF EXISTS boxpp_it_custom_ids");
  conn->execute("CREATE SEQUENCE boxpp_it_custom_ids START WITH 500");
  conn->execute(R"(
    CREATE TABLE boxpp_it_items (
      id        BIGINT           PRIMARY KEY DEFAULT nextval('boxpp_it_custom_ids'),
      title     VARCHAR(255)     NOT NULL,
      quantity  INTEGER          NOT NULL,
      price     DOUBLE PRECISION NOT NULL,
      active    BOOLEAN          NOT NULL,
      notes     TEXT             NULL,
      created_at TIMESTAMPTZ(3)  NOT NULL
    ))");

  const auto [draft, err] = SqlItemDraftValidator::create("custom", 1, 1.0, true, std::nullopt, std::chrono::system_clock::now());
  ASSERT_FALSE(err.has_value()) << *err;

  boxpp::PostgresSqlppRowWriter first(*conn, postgres_it::Items{});
  const auto firstResult = SqlItemDraftValidator::write(*draft, first);
  ASSERT_FALSE(firstResult.error.has_value()) << *firstResult.error;
  EXPECT_EQ(firstResult.id, std::optional<int64_t>{500});

  boxpp::PostgresSqlppRowWriter second(*conn, postgres_it::Items{});
  const auto secondResult = SqlItemDraftValidator::write(*draft, second);
  ASSERT_FALSE(secondResult.error.has_value()) << *secondResult.error;
  EXPECT_EQ(secondResult.id, std::optional<int64_t>{501});

  conn->execute("DROP TABLE boxpp_it_items");
  conn->execute("DROP SEQUENCE boxpp_it_custom_ids");
}
