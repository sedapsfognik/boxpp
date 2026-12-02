#pragma once

// sqlpp11 definition of the notes table — what sqlpp11-ddl2cpp generates
// (condensed with a macro here). One definition serves both databases: the
// schema in NotesStorage.cpp uses matching column types on MySQL and PostgreSQL.
//
//   column      MySQL                 PostgreSQL       model field (types)
//   id          BIGINT AUTO_INCREMENT BIGSERIAL        NoteId     (spec/types)
//   public_id   CHAR(36)              UUID             uuid       (boxpp::Uuid)
//   text        VARCHAR(1024)         VARCHAR(1024)    NoteText   (spec/types)
//   pinned      BOOLEAN (TINYINT(1))  BOOLEAN          boolean
//   attachment  MEDIUMTEXT NULL       TEXT NULL        base64     (boxpp::Base64)
//   remind_in   BIGINT NULL           BIGINT NULL      ms         (std::chrono::milliseconds)
//   created_at  DATETIME(3)           TIMESTAMPTZ(3)   timestamp  (system_clock::time_point)
//
// The model fields carry the types; the table only knows the wire primitives.

#include <sqlpp11/char_sequence.h>
#include <sqlpp11/data_types.h>
#include <sqlpp11/table.h>

#define DEMO_NOTES_COLUMN(Struct, sqlName, member, ...)                                                                                                         \
  struct Struct                                                                                                                                                \
  {                                                                                                                                                            \
    struct _alias_t                                                                                                                                            \
    {                                                                                                                                                          \
      static constexpr const char _literal[] = sqlName;                                                                                                        \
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

namespace demo::storage
{
namespace Notes_
{

DEMO_NOTES_COLUMN(Id, "id", id, sqlpp::bigint, sqlpp::tag::must_not_insert, sqlpp::tag::must_not_update)
DEMO_NOTES_COLUMN(PublicId, "public_id", publicId, sqlpp::varchar, sqlpp::tag::require_insert, sqlpp::tag::must_not_update)
DEMO_NOTES_COLUMN(Text, "text", text, sqlpp::varchar, sqlpp::tag::require_insert)
DEMO_NOTES_COLUMN(Pinned, "pinned", pinned, sqlpp::boolean, sqlpp::tag::require_insert)
DEMO_NOTES_COLUMN(Attachment, "attachment", attachment, sqlpp::text, sqlpp::tag::can_be_null)
DEMO_NOTES_COLUMN(RemindIn, "remind_in", remindIn, sqlpp::bigint, sqlpp::tag::can_be_null)
DEMO_NOTES_COLUMN(CreatedAt, "created_at", createdAt, sqlpp::time_point, sqlpp::tag::must_not_insert, sqlpp::tag::must_not_update)

} // namespace Notes_

struct Notes : sqlpp::table_t<Notes, Notes_::Id, Notes_::PublicId, Notes_::Text, Notes_::Pinned, Notes_::Attachment, Notes_::RemindIn, Notes_::CreatedAt>
{
  struct _alias_t
  {
    static constexpr const char _literal[] = "notes";
    using _name_t                          = sqlpp::make_char_sequence<sizeof(_literal), _literal>;
    template<typename T>
    struct _member_t
    {
      T notes;
      T& operator()()
      {
        return notes;
      }
      const T& operator()() const
      {
        return notes;
      }
    };
  };
};

} // namespace demo::storage

#undef DEMO_NOTES_COLUMN
