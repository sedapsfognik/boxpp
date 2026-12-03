#pragma once

// sqlpp11 definitions of the demo's tables — what sqlpp11-ddl2cpp generates
// (condensed with a macro here). Schemas: NotesStorage.cpp.
//
// notes — PostgreSQL `notes` database:
//   column      PostgreSQL       model field (types)
//   id          BIGSERIAL        NoteId     (spec/types)
//   public_id   UUID             uuid       (boxpp::Uuid)
//   text        VARCHAR(1024)    NoteText   (spec/types)
//   pinned      BOOLEAN          boolean
//   attachment  TEXT NULL        base64     (boxpp::Base64)
//   remind_in   BIGINT NULL      ms         (std::chrono::milliseconds)
//   created_at  TIMESTAMPTZ(3)   timestamp  (system_clock::time_point)
//
// note_audit — MySQL `audit` database: one row per stored note.
//   id BIGINT AUTO_INCREMENT, note_public_id CHAR(36), action VARCHAR(16), at DATETIME(3)
//
// The model fields carry the types; the tables only know the wire primitives.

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

namespace NoteAudit_
{

DEMO_NOTES_COLUMN(Id, "id", id, sqlpp::bigint, sqlpp::tag::must_not_insert, sqlpp::tag::must_not_update)
DEMO_NOTES_COLUMN(NotePublicId, "note_public_id", notePublicId, sqlpp::varchar, sqlpp::tag::require_insert)
DEMO_NOTES_COLUMN(Action, "action", action, sqlpp::varchar, sqlpp::tag::require_insert)
DEMO_NOTES_COLUMN(At, "at", at, sqlpp::time_point, sqlpp::tag::must_not_insert, sqlpp::tag::must_not_update)

} // namespace NoteAudit_

struct NoteAudit : sqlpp::table_t<NoteAudit, NoteAudit_::Id, NoteAudit_::NotePublicId, NoteAudit_::Action, NoteAudit_::At>
{
  struct _alias_t
  {
    static constexpr const char _literal[] = "note_audit";
    using _name_t                          = sqlpp::make_char_sequence<sizeof(_literal), _literal>;
    template<typename T>
    struct _member_t
    {
      T noteAudit;
      T& operator()()
      {
        return noteAudit;
      }
      const T& operator()() const
      {
        return noteAudit;
      }
    };
  };
};

} // namespace demo::storage

#undef DEMO_NOTES_COLUMN
