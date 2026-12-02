#include <boxpp/adapters/sqlpp/sqlpp_row_writer.hpp>

namespace boxpp
{

SqlppRowWriter::SqlppRowWriter(uint64_t id) : id_(id)
{
}

void SqlppRowWriter::setExecutor(Executor exec)
{
  executor_ = std::move(exec);
}

bool SqlppRowWriter::hasExecutor() const noexcept
{
  return static_cast<bool>(executor_);
}

bool SqlppRowWriter::empty() const noexcept
{
  return fields_.empty();
}

size_t SqlppRowWriter::size() const noexcept
{
  return fields_.size();
}

const std::map<std::string, SqlppRowWriter::FieldValue, std::less<>>& SqlppRowWriter::fields() const noexcept
{
  return fields_;
}

bool SqlppRowWriter::isUpdate() const noexcept
{
  return id_.has_value();
}

std::optional<uint64_t> SqlppRowWriter::updateId() const noexcept
{
  return id_;
}

const std::optional<uint64_t>& SqlppRowWriter::id() const noexcept
{
  return id_;
}

SqlppRowWriter& SqlppRowWriter::skip(std::initializer_list<std::string_view> fields)
{
  for (auto f : fields)
    skipFields_.emplace(f);
  return *this;
}

bool SqlppRowWriter::isSkipped(std::string_view fieldName) const noexcept
{
  return skipFields_.find(fieldName) != skipFields_.end();
}

std::string_view SqlppRowWriter::getMimeType() const
{
  return "application/x-sqlpp-row";
}

std::optional<int64_t> SqlppRowWriter::commit()
{
  if (!executor_)
    return std::nullopt;

  if (fields_.empty())
    return std::nullopt;

  return executor_(*this);
}

std::optional<std::string> SqlppRowWriter::setInt8Field(std::string_view fieldName, int8_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<int64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setInt16Field(std::string_view fieldName, int16_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<int64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setInt32Field(std::string_view fieldName, int32_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<int64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setInt64Field(std::string_view fieldName, int64_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setUInt8Field(std::string_view fieldName, uint8_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<uint64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setUInt16Field(std::string_view fieldName, uint16_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<uint64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setUInt32Field(std::string_view fieldName, uint32_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<uint64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setUInt64Field(std::string_view fieldName, uint64_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setStringField(std::string_view fieldName, const std::string& value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setBoolField(std::string_view fieldName, bool value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setF32Field(std::string_view fieldName, float value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<double>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setF64Field(std::string_view fieldName, double value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriter::setRawJsonField(std::string_view fieldName, const std::string& jsonStr)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ jsonStr });
  return std::nullopt;
}

} // namespace boxpp
