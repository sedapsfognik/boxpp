#pragma once

// sqlpp11 definition of the demo_notes table — the shape sqlpp11-ddl2cpp
// generates. One definition serves both databases: the schema in
// NotesStorage.cpp uses the same column types on MySQL and PostgreSQL
// (BIGINT id, VARCHAR text, BOOLEAN pinned — TINYINT(1) on MySQL, which the
// sqlpp11 boolean type reads and writes as 0/1).

#include <sqlpp11/char_sequence.h>
#include <sqlpp11/data_types.h>
#include <sqlpp11/table.h>

namespace demo::storage
{
namespace DemoNotes_
{

struct Id
{
  struct _alias_t
  {
    static constexpr const char _literal[] = "id";
    using _name_t                          = sqlpp::make_char_sequence<sizeof(_literal), _literal>;
    template<typename T>
    struct _member_t
    {
      T id;
      T& operator()()
      {
        return id;
      }
      const T& operator()() const
      {
        return id;
      }
    };
  };
  using _traits = sqlpp::make_traits<sqlpp::bigint, sqlpp::tag::must_not_insert, sqlpp::tag::must_not_update>;
};

struct Text
{
  struct _alias_t
  {
    static constexpr const char _literal[] = "text";
    using _name_t                          = sqlpp::make_char_sequence<sizeof(_literal), _literal>;
    template<typename T>
    struct _member_t
    {
      T text;
      T& operator()()
      {
        return text;
      }
      const T& operator()() const
      {
        return text;
      }
    };
  };
  using _traits = sqlpp::make_traits<sqlpp::varchar, sqlpp::tag::require_insert>;
};

struct Pinned
{
  struct _alias_t
  {
    static constexpr const char _literal[] = "pinned";
    using _name_t                          = sqlpp::make_char_sequence<sizeof(_literal), _literal>;
    template<typename T>
    struct _member_t
    {
      T pinned;
      T& operator()()
      {
        return pinned;
      }
      const T& operator()() const
      {
        return pinned;
      }
    };
  };
  using _traits = sqlpp::make_traits<sqlpp::boolean, sqlpp::tag::require_insert>;
};

} // namespace DemoNotes_

struct DemoNotes : sqlpp::table_t<DemoNotes, DemoNotes_::Id, DemoNotes_::Text, DemoNotes_::Pinned>
{
  struct _alias_t
  {
    static constexpr const char _literal[] = "demo_notes";
    using _name_t                          = sqlpp::make_char_sequence<sizeof(_literal), _literal>;
    template<typename T>
    struct _member_t
    {
      T demoNotes;
      T& operator()()
      {
        return demoNotes;
      }
      const T& operator()() const
      {
        return demoNotes;
      }
    };
  };
};

} // namespace demo::storage
