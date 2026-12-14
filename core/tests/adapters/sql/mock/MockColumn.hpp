#pragma once

// mock_sqlpp:: mimics sqlpp11's result rows (_apply(), _alias_t, value(), is_null()) without
// including sqlpp11, so the sqlpp11 readers can be unit-tested without a database.

/// A column alias tag `Tag` for the SQL column `sqlName`, shaped like sqlpp11's: its `_literal`
/// is a char array there, so it is one here.
#define BOXPP_MOCK_COLUMN(Tag, sqlName)                                                                                                                        \
  struct Tag                                                                                                                                                   \
  {                                                                                                                                                            \
    static constexpr const char _literal[] = sqlName; /* safe: sqlpp11's alias shape is a char array */                                                        \
  }
