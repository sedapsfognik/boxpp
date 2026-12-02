#include "src/storage/NotesStorage.hpp"

#include "generated/cpp/models/NoteListValidator.hpp"
#include "generated/cpp/models/NoteValidator.hpp"
#include "generated/cpp/models/requests/CreateNoteRequestValidator.hpp"
#include "src/storage/NotesTable.hpp"

#include <boxpp/adapters/mysql/sqlpp/mysql_sqlpp_result_reader.hpp>
#include <boxpp/adapters/mysql/sqlpp/mysql_sqlpp_row_reader.hpp>
#include <boxpp/adapters/mysql/sqlpp/mysql_sqlpp_row_writer.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_result_reader.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_reader.hpp>
#include <boxpp/adapters/postgres/sqlpp/postgres_sqlpp_row_writer.hpp>

#include <exception>
#include <type_traits>
#include <string>

namespace demo::storage
{

namespace
{

// The schema, per dialect. Matching column types on both databases, so one
// sqlpp11 table definition (NotesTable.hpp) serves both.
constexpr const char* kMysqlSchema = "CREATE TABLE IF NOT EXISTS notes ("
                                     "  id         BIGINT        NOT NULL AUTO_INCREMENT PRIMARY KEY,"
                                     "  public_id  CHAR(36)      NOT NULL UNIQUE,"
                                     "  text       VARCHAR(1024) NOT NULL,"
                                     "  pinned     BOOLEAN       NOT NULL,"
                                     "  attachment MEDIUMTEXT    NULL,"
                                     "  remind_in  BIGINT        NULL,"
                                     "  created_at DATETIME(3)   NOT NULL DEFAULT CURRENT_TIMESTAMP(3)"
                                     ") DEFAULT CHARSET = utf8mb4";

constexpr const char* kPostgresSchema = "CREATE TABLE IF NOT EXISTS notes ("
                                        "  id         BIGSERIAL      PRIMARY KEY,"
                                        "  public_id  UUID           NOT NULL UNIQUE,"
                                        "  text       VARCHAR(1024)  NOT NULL,"
                                        "  pinned     BOOLEAN        NOT NULL,"
                                        "  attachment TEXT           NULL,"
                                        "  remind_in  BIGINT         NULL,"
                                        "  created_at TIMESTAMPTZ(3) NOT NULL DEFAULT now()"
                                        ")";

// Each database's sqlpp11 adapters.
struct Mysql
{
  using RowWriter    = boxpp::MysqlSqlppRowWriter;
  using RowReader    = boxpp::MysqlSqlppRowReader;
  using ResultReader = boxpp::MysqlSqlppResultReader;
};

struct Postgres
{
  using RowWriter    = boxpp::PostgresSqlppRowWriter;
  using RowReader    = boxpp::PostgresSqlppRowReader;
  using ResultReader = boxpp::PostgresSqlppResultReader;
};

template<typename T>
boxpp::CreateResult<T> failure(std::string message)
{
  return { nullptr, std::move(message) };
}

/// Runs fn(connection, adapters) on the configured database; onError(message)
/// turns a missing database or a database error into the result.
template<typename Fn, typename OnError>
auto onDatabase(boxpp::BaseService& service, Fn&& fn, OnError&& onError) -> decltype(onError(std::string()))
{
  try
  {
    if (service.isPostgresEnabled())
    {
      auto conn = service.getPostgres().acquireConnection();
      return fn(*conn, Postgres{});
    }
    if (service.isMysqlEnabled())
    {
      auto conn = service.getMysql().acquireConnection();
      return fn(*conn, Mysql{});
    }
    return onError("no database configured");
  }
  catch (const std::exception& e)
  {
    return onError(std::string("database error: ") + e.what());
  }
}

/// The stored row with this id, read into a Note.
template<typename Db, typename Connection>
std::optional<boxpp::CreateResult<Note>> readNote(Connection& conn, const Notes& notes, int64_t id)
{
  auto rows = conn(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.id == id));
  if (rows.empty())
  {
    return std::nullopt;
  }
  typename Db::RowReader reader(rows.front());
  return NoteValidator::create(reader);
}

} // namespace

bool hasNotesDatabase(const boxpp::BaseService& service)
{
  return service.isPostgresEnabled() || service.isMysqlEnabled();
}

const char* notesDatabaseName(const boxpp::BaseService& service)
{
  if (service.isPostgresEnabled())
    return "PostgreSQL";
  if (service.isMysqlEnabled())
    return "MySQL";
  return "none";
}

std::optional<std::string> ensureNotesTable(boxpp::BaseService& service)
{
  return onDatabase(
    service,
    [](auto& conn, auto db) -> std::optional<std::string>
    {
      conn.execute(std::is_same_v<decltype(db), Postgres> ? kPostgresSchema : kMysqlSchema);
      return std::nullopt;
    },
    [](std::string message) -> std::optional<std::string>
    {
      return "failed to create the notes table: " + message;
    });
}

boxpp::CreateResult<Note> createNote(boxpp::BaseService& service, const CreateNoteRequest& request)
{
  return onDatabase(
    service,
    [&](auto& conn, auto db) -> boxpp::CreateResult<Note>
    {
      using Db = decltype(db);
      const Notes notes{};

      // The request's fields (text, pinned, attachment, remind_in) come from
      // the model; the public id is the service's, created here.
      typename Db::RowWriter writer(conn, notes);
      writer.setStringField("public_id", boxpp::Uuid::generate().value());
      const auto written = CreateNoteRequestValidator::write(request, writer);
      if (written.error)
      {
        return failure<Note>("failed to store the note: " + *written.error);
      }
      if (!written.id || *written.id <= 0)
      {
        return failure<Note>("failed to store the note: the database returned no row id");
      }

      // Read it back: id and created_at are the database's.
      auto stored = readNote<Db>(conn, notes, *written.id);
      if (!stored)
      {
        return failure<Note>("stored note " + std::to_string(*written.id) + " was not found");
      }
      return std::move(*stored);
    },
    failure<Note>);
}

boxpp::CreateResult<NoteList> listNotes(boxpp::BaseService& service)
{
  return onDatabase(
    service,
    [](auto& conn, auto db) -> boxpp::CreateResult<NoteList>
    {
      using Db = decltype(db);
      const Notes notes{};
      typename Db::ResultReader reader(conn(sqlpp::select(sqlpp::all_of(notes)).from(notes).unconditionally().order_by(notes.id.asc())));
      return NoteListValidator::create(reader);
    },
    failure<NoteList>);
}

std::optional<boxpp::CreateResult<Note>> findNote(boxpp::BaseService& service, const boxpp::Uuid& publicId)
{
  return onDatabase(
    service,
    [&](auto& conn, auto db) -> std::optional<boxpp::CreateResult<Note>>
    {
      using Db = decltype(db);
      const Notes notes{};
      auto rows = conn(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.publicId == publicId.value()));
      if (rows.empty())
      {
        return std::nullopt;
      }
      typename Db::RowReader reader(rows.front());
      return NoteValidator::create(reader);
    },
    [](std::string message) -> std::optional<boxpp::CreateResult<Note>>
    {
      return failure<Note>(std::move(message));
    });
}

} // namespace demo::storage
