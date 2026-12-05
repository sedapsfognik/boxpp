#include <boxpp/adapters/detail/sqlpp_row_writer_base.hpp>

namespace boxpp::detail
{

SqlppRowWriterBase::SqlppRowWriterBase(uint64_t id) : id_(id)
{
}

void SqlppRowWriterBase::setExecutor(Executor exec)
{
  executor_ = std::move(exec);
}

bool SqlppRowWriterBase::hasExecutor() const noexcept
{
  return static_cast<bool>(executor_);
}

bool SqlppRowWriterBase::empty() const noexcept
{
  return fields_.empty();
}

size_t SqlppRowWriterBase::size() const noexcept
{
  return fields_.size();
}

const std::map<std::string, SqlppRowWriterBase::FieldValue, std::less<>>& SqlppRowWriterBase::fields() const noexcept
{
  return fields_;
}

bool SqlppRowWriterBase::isUpdate() const noexcept
{
  return id_.has_value();
}

std::optional<uint64_t> SqlppRowWriterBase::updateId() const noexcept
{
  return id_;
}

const std::optional<uint64_t>& SqlppRowWriterBase::id() const noexcept
{
  return id_;
}

SqlppRowWriterBase& SqlppRowWriterBase::skip(std::initializer_list<std::string_view> fields)
{
  for (auto f : fields)
    skipFields_.emplace(f);
  return *this;
}

bool SqlppRowWriterBase::isSkipped(std::string_view fieldName) const noexcept
{
  return skipFields_.find(fieldName) != skipFields_.end();
}

std::optional<int64_t> SqlppRowWriterBase::commit()
{
  if (!executor_)
    return std::nullopt;

  if (fields_.empty())
    return std::nullopt;

  return executor_(*this);
}

std::optional<std::string> SqlppRowWriterBase::setInt8Field(std::string_view fieldName, int8_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<int64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setInt16Field(std::string_view fieldName, int16_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<int64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setInt32Field(std::string_view fieldName, int32_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<int64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setInt64Field(std::string_view fieldName, int64_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt8Field(std::string_view fieldName, uint8_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<uint64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt16Field(std::string_view fieldName, uint16_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<uint64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt32Field(std::string_view fieldName, uint32_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<uint64_t>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt64Field(std::string_view fieldName, uint64_t value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setStringField(std::string_view fieldName, const std::string& value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setBoolField(std::string_view fieldName, bool value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setF32Field(std::string_view fieldName, float value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ static_cast<double>(value) });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setF64Field(std::string_view fieldName, double value)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ value });
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setRawJsonField(std::string_view fieldName, const std::string& jsonStr)
{
  if (!isSkipped(fieldName))
    fields_.insert_or_assign(std::string(fieldName), FieldValue{ jsonStr });
  return std::nullopt;
}

} // namespace boxpp::detail
