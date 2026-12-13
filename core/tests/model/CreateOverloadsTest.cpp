// A validator's create(fields…) and its create<Reader>(Reader&) don't compete: a
// model whose one field is an array takes its vector through create(fields…), a
// non-const one included (the template only takes an IDataReader).

#include "models/SqlItemList.hpp"
#include "models/SqlItemListValidator.hpp"
#include "models/SqlItemValidator.hpp"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <gtest/gtest.h>

namespace
{

TEST(CreateOverloadsTest, AnArrayFieldIsTakenFromANonConstVector)
{
  const auto [item, itemError] = SqlItemValidator::create(1, "pen", 2, 1.5, true, std::nullopt, std::chrono::system_clock::time_point{});
  ASSERT_TRUE(item) << itemError.value_or("");

  std::vector<SqlItem> items{*item};
  const auto [list, listError] = SqlItemListValidator::create(items);
  ASSERT_TRUE(list) << listError.value_or("");
  ASSERT_EQ(list->items().size(), 1u);
  const auto* const first = boxpp::firstOf(list->items());
  ASSERT_NE(first, nullptr);
  EXPECT_EQ(first->title(), "pen");
}

} // namespace
