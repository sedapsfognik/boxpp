#pragma once

// A ddl2cpp-style sqlpp11 table for the database round-trip tests (SqlppIntegrationTest):
// what sqlpp11-ddl2cpp would generate for boxpp_it_items, written out by these macros.

#include <sqlpp11/sqlpp11.h>

// One column of a ddl2cpp-style table definition.
#define BOXPP_IT_COLUMN(Struct, sqlName, member, ...)                                                                                                          \
  struct Struct                                                                                                                                                \
  {                                                                                                                                                            \
    struct _alias_t                                                                                                                                            \
    {                                                                                                                                                          \
      static constexpr const char _literal[] = sqlName; /* safe: sqlpp11's alias shape is a char array */                                                      \
      using _name_t                          = sqlpp::make_char_sequence<sizeof(_literal), _literal>;                                                          \
      template<typename T>                                                                                                                                     \
      struct _member_t                                                                                                                                         \
      {                                                                                                                                                        \
        T member;                                                                                                                                              \
        T& operator()()                                                                                                                                        \
        {                                                                                                                                                      \
          return member;                                                                                                                                       \
        }                                                                                                                                                      \
        const T& operator()() const                                                                                                                            \
        {                                                                                                                                                      \
          return member;                                                                                                                                       \
        }                                                                                                                                                      \
      };                                                                                                                                                       \
    };                                                                                                                                                         \
    using _traits = sqlpp::make_traits<__VA_ARGS__>;                                                                                                           \
  };

// The boxpp_it_items table over the given column structs.
#define BOXPP_IT_TABLE(Name, ...)                                                                                                                              \
  struct Name : sqlpp::table_t<Name, __VA_ARGS__>                                                                                                              \
  {                                                                                                                                                            \
    struct _alias_t                                                                                                                                            \
    {                                                                                                                                                          \
      static constexpr const char _literal[] = "boxpp_it_items"; /* safe: sqlpp11's alias shape is a char array */                                             \
      using _name_t                          = sqlpp::make_char_sequence<sizeof(_literal), _literal>;                                                          \
      template<typename T>                                                                                                                                     \
      struct _member_t                                                                                                                                         \
      {                                                                                                                                                        \
        T boxppItItems;                                                                                                                                        \
        T& operator()()                                                                                                                                        \
        {                                                                                                                                                      \
          return boxppItItems;                                                                                                                                 \
        }                                                                                                                                                      \
        const T& operator()() const                                                                                                                            \
        {                                                                                                                                                      \
          return boxppItItems;                                                                                                                                 \
        }                                                                                                                                                      \
      };                                                                                                                                                       \
    };                                                                                                                                                         \
  };
