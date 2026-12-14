#pragma once

// The sqlpp11 adapters every database-agnostic test runs against: the MySQL and the
// PostgreSQL one of each kind (TYPED_TEST_SUITE).

#include <boxpp/adapters/sql/MysqlSqlppResultReader.hpp>
#include <boxpp/adapters/sql/MysqlSqlppRowReader.hpp>
#include <boxpp/adapters/sql/MysqlSqlppRowWriter.hpp>
#include <boxpp/adapters/sql/PostgresSqlppResultReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>
#include <boxpp/adapters/sql/PostgresSqlppRowWriter.hpp>
#include <gtest/gtest.h>

namespace sqlpp_test
{

using RowReaderTypes    = ::testing::Types<boxpp::MysqlSqlppRowReader, boxpp::PostgresSqlppRowReader>;
using ResultReaderTypes = ::testing::Types<boxpp::MysqlSqlppResultReader, boxpp::PostgresSqlppResultReader>;
using RowWriterTypes    = ::testing::Types<boxpp::MysqlSqlppRowWriter, boxpp::PostgresSqlppRowWriter>;

} // namespace sqlpp_test
