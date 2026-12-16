// MySQL round trip of the sqlpp11 adapters against a real server.
//
// Configure the server with environment variables (the suite is skipped when
// BOXPP_TEST_MYSQL_HOST is not set):
//   BOXPP_TEST_MYSQL_HOST      e.g. 127.0.0.1
//   BOXPP_TEST_MYSQL_PORT      default 3306
//   BOXPP_TEST_MYSQL_USER      default root
//   BOXPP_TEST_MYSQL_PASSWORD  default empty
//   BOXPP_TEST_MYSQL_DATABASE  default boxpp_test (must exist)
// The tests drop and recreate the table boxpp_it_items in that database.

#include "adapters/sql/SqlppIntegrationTest.hpp"
#include "adapters/sql/SqlppTestEnvironment.hpp"
#include "adapters/sql/SqlppTestTable.hpp"

#include <memory>
#include <optional>
#include <string>

#include <boxpp/adapters/sql/MysqlSqlppResultReader.hpp>
#include <boxpp/adapters/sql/MysqlSqlppRowReader.hpp>
#include <boxpp/adapters/sql/MysqlSqlppRowWriter.hpp>
#include <sqlpp11/mysql/mysql.h>

namespace mysql_it
{

// What sqlpp11-ddl2cpp generates for the CREATE TABLE in MysqlDb::recreateTable():
// BIGINT UNSIGNED AUTO_INCREMENT → integer_unsigned, TINYINT(1) → tinyint (an
// integer column, read into the boolean `active` model field).
BOXPP_IT_COLUMN(Id, "id", id, sqlpp::bigint_unsigned, sqlpp::tag::must_not_insert, sqlpp::tag::must_not_update)
BOXPP_IT_COLUMN(InsertableId, "id", id, sqlpp::bigint_unsigned, sqlpp::tag::can_be_null)
BOXPP_IT_COLUMN(Title, "title", title, sqlpp::varchar, sqlpp::tag::require_insert)
BOXPP_IT_COLUMN(Quantity, "quantity", quantity, sqlpp::integer, sqlpp::tag::require_insert)
BOXPP_IT_COLUMN(Price, "price", price, sqlpp::floating_point, sqlpp::tag::require_insert)
BOXPP_IT_COLUMN(Active, "active", active, sqlpp::tinyint, sqlpp::tag::require_insert)
BOXPP_IT_COLUMN(Notes, "notes", notes, sqlpp::text, sqlpp::tag::can_be_null)
BOXPP_IT_COLUMN(CreatedAt, "created_at", createdAt, sqlpp::time_point, sqlpp::tag::require_insert)

BOXPP_IT_TABLE(Items, Id, Title, Quantity, Price, Active, Notes, CreatedAt)
BOXPP_IT_TABLE(ItemsExplicitId, InsertableId, Title, Quantity, Price, Active, Notes, CreatedAt)

} // namespace mysql_it

struct MysqlDb
{
  using Connection      = sqlpp::mysql::connection;
  using RowReader       = boxpp::MysqlSqlppRowReader;
  using ResultReader    = boxpp::MysqlSqlppResultReader;
  using RowWriter       = boxpp::MysqlSqlppRowWriter;
  using Items           = mysql_it::Items;
  using ItemsExplicitId = mysql_it::ItemsExplicitId;

  static std::optional<std::string> skipReason()
  {
    if (sqlpp_it::env("BOXPP_TEST_MYSQL_HOST").empty())
    {
      return "BOXPP_TEST_MYSQL_HOST is not set — no MySQL server to test against";
    }

    return std::nullopt;
  }

  static std::unique_ptr<Connection> connect()
  {
    const auto port = sqlpp_it::port("BOXPP_TEST_MYSQL_PORT", "3306");
    if (!port.has_value())
    {
      ADD_FAILURE() << "BOXPP_TEST_MYSQL_PORT is not a port number";
      return nullptr;
    }

    const auto config      = std::make_shared<sqlpp::mysql::connection_config>();
    config->host           = sqlpp_it::env("BOXPP_TEST_MYSQL_HOST");
    config->port           = *port;
    config->user           = sqlpp_it::env("BOXPP_TEST_MYSQL_USER", "root");
    config->password       = sqlpp_it::env("BOXPP_TEST_MYSQL_PASSWORD");
    config->database       = sqlpp_it::env("BOXPP_TEST_MYSQL_DATABASE", "boxpp_test");
    config->charset        = "utf8mb4";
    config->auto_reconnect = false; // MYSQL_OPT_RECONNECT is deprecated (same as MysqlClient)
    return std::make_unique<Connection>(config);
  }

  static void recreateTable(Connection& conn)
  {
    conn.execute("DROP TABLE IF EXISTS boxpp_it_items");
    conn.execute(R"(
      CREATE TABLE boxpp_it_items (
        id        BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
        title     VARCHAR(255)    NOT NULL,
        quantity  INT             NOT NULL,
        price     DOUBLE          NOT NULL,
        active    TINYINT(1)      NOT NULL,
        notes     TEXT            NULL,
        created_at DATETIME(3)    NOT NULL
      ) DEFAULT CHARSET = utf8mb4)");
  }
};

INSTANTIATE_TYPED_TEST_SUITE_P(Mysql, SqlppIntegrationTest, ::testing::Types<MysqlDb>);
