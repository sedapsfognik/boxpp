#pragma once

#include "models/SqlItemDraftValidator.hpp"
#include "models/SqlItemListValidator.hpp"
#include "models/SqlItemValidator.hpp"

#include <boxpp/CheckedAccess.hpp>
#include <gtest/gtest.h>
#include <sqlpp11/sqlpp11.h>

template<typename Db>
std::unique_ptr<typename Db::Connection>& testConnection() noexcept
{
  static std::unique_ptr<typename Db::Connection> connection;
  return connection;
}

template<typename Db>
typename Db::Connection& connection() noexcept
{
  return *testConnection<Db>(); // safe: a test runs only after SetUp opened it (ASSERT_NE)
}

template<typename Db>
std::optional<std::int64_t> insertDraft(const std::string& title, std::int32_t quantity, double price, bool active, const std::optional<std::string>& notes)
{
  const auto [draft, createErr] = SqlItemDraftValidator::create(title, quantity, price, active, notes, itemsCreatedAt);
  EXPECT_FALSE(createErr.has_value()) << createErr.value_or("");
  if (!draft)
  {
    return std::nullopt;
  }

  typename Db::RowWriter writer(connection<Db>(), typename Db::Items{});
  writer.skip({"id"});
  const auto result = SqlItemDraftValidator::write(*draft, writer);
  EXPECT_FALSE(result.error.has_value()) << result.error.value_or("");
  return result.id;
}

template<typename Db>
std::shared_ptr<SqlItem> readItem(std::int64_t id)
{
  const typename Db::Items t{};
  auto rows = connection<Db>()(sqlpp::select(sqlpp::all_of(t)).from(t).where(t.id == static_cast<uint64_t>(id)));
  // A sqlpp11 result is a single-pass range: the first row, if there is one.
  for (const auto& row : rows)
  {
    typename Db::RowReader reader(row);
    const auto [item, error] = SqlItemValidator::read(reader);
    EXPECT_FALSE(error.has_value()) << error.value_or("");
    return item;
  }

  return nullptr;
}

template<typename Db>
std::shared_ptr<SqlItemList> readAll()
{
  const typename Db::Items t{};
  typename Db::ResultReader reader(connection<Db>()(sqlpp::select(sqlpp::all_of(t)).from(t).unconditionally().order_by(t.id.asc())));
  const auto [list, error] = SqlItemListValidator::read(reader);
  EXPECT_FALSE(error.has_value()) << error.value_or("");
  return list;
}
