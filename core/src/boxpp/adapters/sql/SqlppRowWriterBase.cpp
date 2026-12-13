#include <boxpp/adapters/sql/SqlppRowWriterBase.hpp>

namespace boxpp::detail
{

SqlppRowWriterBase::SqlppRowWriterBase() noexcept = default;

SqlppRowWriterBase::SqlppRowWriterBase(const uint64_t id) noexcept : id_(id)
{
}

SqlppRowWriterBase::SqlppRowWriterBase(SqlppRowWriterBase&& other) noexcept = default;

SqlppRowWriterBase& SqlppRowWriterBase::operator=(SqlppRowWriterBase&& other) noexcept = default;

SqlppRowWriterBase::~SqlppRowWriterBase() noexcept = default;

void SqlppRowWriterBase::setExecutor(Executor executor) noexcept
{
  executor_ = std::move(executor);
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

SqlppRowWriterBase& SqlppRowWriterBase::skip(std::initializer_list<std::string_view> fields) noexcept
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

CommitResult SqlppRowWriterBase::commit() noexcept
{
  if (!executor_ || fields_.empty())
  {
    return {};
  }

  return executor_(*this);
}

CommitResult SqlppRowWriterBase::failedWrite(const std::exception& error) const noexcept
{
  return CommitResult{std::nullopt, std::string(isUpdate() ? "UPDATE" : "INSERT") + " failed: " + error.what()};
}

std::optional<std::string> SqlppRowWriterBase::setInt8Field(const std::string_view fieldName, const int8_t value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<int64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setInt16Field(const std::string_view fieldName, const int16_t value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<int64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setInt32Field(const std::string_view fieldName, const int32_t value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<int64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setInt64Field(const std::string_view fieldName, const int64_t value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt8Field(const std::string_view fieldName, const uint8_t value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<uint64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt16Field(const std::string_view fieldName, const uint16_t value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<uint64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt32Field(const std::string_view fieldName, const uint32_t value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<uint64_t>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setUInt64Field(const std::string_view fieldName, const uint64_t value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setStringField(const std::string_view fieldName, const std::string& value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setBoolField(const std::string_view fieldName, const bool value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setF32Field(const std::string_view fieldName, const float value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{static_cast<double>(value)});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setF64Field(const std::string_view fieldName, const double value) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{value});
  }
  return std::nullopt;
}

std::optional<std::string> SqlppRowWriterBase::setRawJsonField(const std::string_view fieldName, const std::string& jsonStr) noexcept
{
  if (!isSkipped(fieldName))
  {
    fields_.insert_or_assign(std::string(fieldName), FieldValue{jsonStr});
  }
  return std::nullopt;
}

} // namespace boxpp::detail
