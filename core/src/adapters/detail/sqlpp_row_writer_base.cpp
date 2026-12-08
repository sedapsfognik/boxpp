#include <boxpp/adapters/detail/sqlpp_row_writer_base.hpp>

namespace boxpp::detail
{

SqlppRowWriterBase::SqlppRowWriterBase(const uint64_t id) : id_(id)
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

std::uint64_t SqlppRowWriterBase::size() const noexcept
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
  for (const auto f : fields)
  {
    skipFields_.emplace(f);
  }
  return *this;
}

bool SqlppRowWriterBase::isSkipped(const std::string_view fieldName) const noexcept
{
  return skipFields_.find(fieldName) != skipFields_.end();
}

std::optional<int64_t> SqlppRowWriterBase::commit()
{
  if (!executor_)
  {
    return std::nullopt;
  }

  if (fields_.empty())
  {
    return std::nullopt;
  }

  return executor_(*this);
}

std::optional<std::string> SqlppRowWriterBase::setInt8Field(const std::string_view fieldName, const int8_t value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<int64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setInt16Field(const std::string_view fieldName, const int16_t value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<int64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setInt32Field(const std::string_view fieldName, const int32_t value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<int64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setInt64Field(const std::string_view fieldName, const int64_t value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt8Field(const std::string_view fieldName, const uint8_t value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<uint64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt16Field(const std::string_view fieldName, const uint16_t value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<uint64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt32Field(const std::string_view fieldName, const uint32_t value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<uint64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt64Field(const std::string_view fieldName, const uint64_t value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setStringField(const std::string_view fieldName, const std::string& value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setBoolField(const std::string_view fieldName, const bool value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setF32Field(const std::string_view fieldName, const float value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<double>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setF64Field(const std::string_view fieldName, const double value)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setRawJsonField(const std::string_view fieldName, const std::string& jsonStr)
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{jsonStr});
  }
  return std::nullopt;
}

} // namespace boxpp::detail
