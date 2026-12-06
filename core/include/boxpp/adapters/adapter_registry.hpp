#pragma once

#include "data_reader.hpp"
#include "data_writer.hpp"

#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>

#include <google/protobuf/message.h>

#include <string_view>
#include <type_traits>

namespace boxpp
{

// Registry for auto-registering data adapters
class AdapterRegistry
{
public:
  // Factory function types
  using StringReaderFactory   = std::function<std::unique_ptr<IDataReader>(const std::string&)>;
  using ProtobufReaderFactory = std::function<std::unique_ptr<IDataReader>(const google::protobuf::Message&)>;

  // Unified writer factory - all writers now accept an output reference
  template<typename T>
  using WriterFactory = std::function<std::unique_ptr<IDataWriter>(T&)>;

  static AdapterRegistry& instance()
  {
    static AdapterRegistry registry;
    return registry;
  }

  // Register factories (used by adapters during static initialization)
  void registerStringReader(std::string_view mimeType, StringReaderFactory factory)
  {
    const std::string key(mimeType);
    if (stringReaders_.count(key))
    {
      throw std::runtime_error("Duplicate string reader registration for MIME type: " + key);
    }
    stringReaders_[key] = std::move(factory);
  }

  void registerProtobufReader(std::string_view mimeType, ProtobufReaderFactory factory)
  {
    const std::string key(mimeType);
    if (protobufReaders_.count(key))
    {
      throw std::runtime_error("Duplicate protobuf reader registration for MIME type: " + key);
    }
    protobufReaders_[key] = std::move(factory);
  }

  // Register JSON writer (writes to nlohmann::json or rapidjson::Document)
  template<typename JsonType>
  void registerJsonWriter(std::string_view mimeType, WriterFactory<JsonType> factory)
  {
    const std::string key(mimeType);
    if (jsonWriters_.count(key))
    {
      throw std::runtime_error("Duplicate JSON writer registration for MIME type: " + key);
    }
    // Type-erase the factory to store in a single map
    jsonWriters_[key] = [factory = std::move(factory)](void* output) -> std::unique_ptr<IDataWriter>
    {
      return factory(*static_cast<JsonType*>(output));
    };
  }

  // Register protobuf writer (writes to google::protobuf::Message)
  void registerProtobufWriter(std::string_view mimeType, WriterFactory<google::protobuf::Message> factory)
  {
    const std::string key(mimeType);
    if (protobufWriters_.count(key))
    {
      throw std::runtime_error("Duplicate protobuf writer registration for MIME type: " + key);
    }
    protobufWriters_[key] = std::move(factory);
  }

  // Generic template interface for creating readers
  template<typename T>
  std::unique_ptr<IDataReader> createReader(std::string_view mimeType, const T& data) const
  {
    if constexpr (std::is_same_v<T, std::string>)
    {
      const auto it = stringReaders_.find(std::string(mimeType));
      if (it != stringReaders_.end())
      {
        return it->second(data);
      }
      return nullptr;
    }
    else if constexpr (std::is_base_of_v<google::protobuf::Message, T>)
    {
      const auto it = protobufReaders_.find(std::string(mimeType));
      if (it != protobufReaders_.end())
      {
        return it->second(data);
      }
      return nullptr;
    }
    else
    {
      static_assert(std::is_same_v<T, std::string> || std::is_base_of_v<google::protobuf::Message, T>,
                    "createReader only supports std::string or "
                    "google::protobuf::Message types");
      return nullptr;
    }
  }

  // Generic template interface for creating writers
  // Supports nlohmann::json, rapidjson::Document, and google::protobuf::Message
  template<typename T>
  std::unique_ptr<IDataWriter> createWriter(std::string_view mimeType, T& output) const
  {
    if constexpr (std::is_base_of_v<google::protobuf::Message, T>)
    {
      const auto it = protobufWriters_.find(std::string(mimeType));
      if (it != protobufWriters_.end())
      {
        return it->second(output);
      }
      return nullptr;
    }
    else
    {
      // JSON types (nlohmann::json, rapidjson::Document, etc.)
      const auto it = jsonWriters_.find(std::string(mimeType));
      if (it != jsonWriters_.end())
      {
        return it->second(&output);
      }
      return nullptr;
    }
  }

private:
  AdapterRegistry()                                  = default;
  AdapterRegistry(const AdapterRegistry&)            = delete;
  AdapterRegistry& operator=(const AdapterRegistry&) = delete;

  std::map<std::string, StringReaderFactory> stringReaders_;
  std::map<std::string, ProtobufReaderFactory> protobufReaders_;

  // Type-erased JSON writer factories (nlohmann::json, rapidjson::Document,
  // etc.)
  std::map<std::string, std::function<std::unique_ptr<IDataWriter>(void*)>> jsonWriters_;

  // Protobuf writer factories
  std::map<std::string, WriterFactory<google::protobuf::Message>> protobufWriters_;
};

} // namespace boxpp
