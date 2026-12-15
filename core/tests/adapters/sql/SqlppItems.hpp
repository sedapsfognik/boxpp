#pragma once

// What the SQL integration tests do with the database (SqlppIntegrationTest.hpp): the test's connection,
// opened by the fixture's SetUp and closed by its TearDown, and the items written and read through it,
// each through boxpp's SQL readers and writers. Free functions over the database `Db`, so a typed test
// calls them by name: `insertDraft<TypeParam>(…)`.

#include "models/SqlItem.hpp"
#include "models/SqlItemList.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

/// A fixed creation time with millisecond precision.
inline constexpr std::chrono::system_clock::time_point itemsCreatedAt{std::chrono::milliseconds(1700000000123)};

/// The running test's connection: set by SqlppIntegrationTest::SetUp, reset by its TearDown.
template<typename Db>
std::unique_ptr<typename Db::Connection>& testConnection() noexcept;

/// The running test's connection (a test only runs once SetUp opened it).
template<typename Db>
typename Db::Connection& connection() noexcept;

/// INSERTs a draft through RowWriter; returns the id commit() reported.
template<typename Db>
std::optional<std::int64_t> insertDraft(const std::string& title, std::int32_t quantity, double price, bool active, const std::optional<std::string>& notes);

/// SELECTs one row by id and reads it through RowReader into a SqlItem.
template<typename Db>
std::shared_ptr<SqlItem> readItem(std::int64_t id);

/// SELECTs every row (by id) and reads the result set through ResultReader.
template<typename Db>
std::shared_ptr<SqlItemList> readAll();

#include "SqlppItems.tpp"
