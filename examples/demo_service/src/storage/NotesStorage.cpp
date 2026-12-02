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
#include <string>

namespace demo::storage
{

namespace
{

// The schema, per dialect. Same column types on both databases, so one
// sqlpp11 table definition (NotesTable.hpp) serves both.
constexpr const char* kMysqlSchema = "CREATE TABLE IF NOT EXISTS demo_notes ("
                                     "  id     BIGINT        NOT NULL AUTO_INCREMENT PRIMARY KEY,"
                                     "  text   VARCHAR(1024) NOT NULL,"
                                     "  pinned BOOLEAN       NOT NULL"
                                     ") DEFAULT CHARSET = utf8mb4";

constexpr const char* kPostgresSchema = "CREATE TABLE IF NOT EXISTS demo_notes ("
                                        "  id     BIGSERIAL     PRIMARY KEY,"
                                        "  text   VARCHAR(1024) NOT NULL,"
                                        "  pinned BOOLEAN       NOT NULL"
                                        ")";

template<typename T>
boxpp::CreateResult<T> failure(std::string message)
{
  return { nullptr, std::move(message) };
}

// ---------------------------------------------------------------------------
// The queries, written once. Each database instantiates them with its own
// adapters (MysqlSqlpp* / PostgresSqlpp*) and connection type.
// ---------------------------------------------------------------------------

template<typename RowWriter, typename RowReader, typename Connection>
boxpp::CreateResult<Note> createNoteIn(Connection& conn, const CreateNoteRequest& request)
{
  const DemoNotes notes{};

  RowWriter writer(conn, notes);
  const auto written = CreateNoteRequestValidator::write(request, writer);
  if (written.error)
  {
    return failure<Note>("failed to store the note: " + *written.error);
  }
  if (!written.id || *written.id <= 0)
  {
    return failure<Note>("failed to store the note: the database returned no row id");
  }

  auto rows = conn(sqlpp::select(sqlpp::all_of(notes)).from(notes).where(notes.id == *written.id));
  if (rows.empty())
  {
    return failure<Note>("stored note " + std::to_string(*written.id) + " was not found");
  }

  RowReader reader(rows.front());
  return NoteValidator::create(reader);
}

template<typename ResultReader, typename Connection>
boxpp::CreateResult<NoteList> listNotesIn(Connection& conn)
{
  const DemoNotes notes{};

  ResultReader reader(conn(sqlpp::select(sqlpp::all_of(notes)).from(notes).unconditionally().order_by(notes.id.asc())));
  return NoteListValidator::create(reader);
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
  try
  {
    if (service.isPostgresEnabled())
    {
      auto conn = service.getPostgres().acquireConnection();
      conn->execute(kPostgresSchema);
    }
    else if (service.isMysqlEnabled())
    {
      auto conn = service.getMysql().acquireConnection();
      conn->execute(kMysqlSchema);
    }
    else
    {
      return std::string("no database configured");
    }
    return std::nullopt;
  }
  catch (const std::exception& e)
  {
    return std::string("failed to create demo_notes: ") + e.what();
  }
}

boxpp::CreateResult<Note> createNote(boxpp::BaseService& service, const CreateNoteRequest& request)
{
  try
  {
    if (service.isPostgresEnabled())
    {
      auto conn = service.getPostgres().acquireConnection();
      return createNoteIn<boxpp::PostgresSqlppRowWriter, boxpp::PostgresSqlppRowReader>(*conn, request);
    }
    if (service.isMysqlEnabled())
    {
      auto conn = service.getMysql().acquireConnection();
      return createNoteIn<boxpp::MysqlSqlppRowWriter, boxpp::MysqlSqlppRowReader>(*conn, request);
    }
    return failure<Note>("no database configured");
  }
  catch (const std::exception& e)
  {
    return failure<Note>(std::string("database error: ") + e.what());
  }
}

boxpp::CreateResult<NoteList> listNotes(boxpp::BaseService& service)
{
  try
  {
    if (service.isPostgresEnabled())
    {
      auto conn = service.getPostgres().acquireConnection();
      return listNotesIn<boxpp::PostgresSqlppResultReader>(*conn);
    }
    if (service.isMysqlEnabled())
    {
      auto conn = service.getMysql().acquireConnection();
      return listNotesIn<boxpp::MysqlSqlppResultReader>(*conn);
    }
    return failure<NoteList>("no database configured");
  }
  catch (const std::exception& e)
  {
    return failure<NoteList>(std::string("database error: ") + e.what());
  }
}

} // namespace demo::storage
