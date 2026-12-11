#pragma once

// Main convenience header for boxpp library
// Include this single header to get access to all boxpp functionality

// A programming error aborts; nothing throws
#include <boxpp/fatal.hpp>

// Base interfaces for models and validators
#include <boxpp/model/model.hpp>
#include <boxpp/model/model_validator.hpp>

// Adapter interfaces
#include <boxpp/adapters/adapter_registry.hpp>
#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/adapters/data_writer.hpp>
#include <boxpp/adapters/reader_factory.hpp>
#include <boxpp/adapters/writer_factory.hpp>

// JSON adapters
#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>

// Protobuf adapters
#include <boxpp/adapters/protobuf/protobuf_reader.hpp>
#include <boxpp/adapters/protobuf/protobuf_writer.hpp>

// Pistache HTTP adapters
#include <boxpp/adapters/pistache/pistache_form_data_reader.hpp>
#include <boxpp/adapters/pistache/pistache_header_reader.hpp>
#include <boxpp/adapters/pistache/url_params_reader.hpp>

// Validator interfaces
#include <boxpp/validators/field_validator.hpp>
#include <boxpp/validators/object_validator.hpp>

// Field validators
#include <boxpp/validators/field/array_field_validator.hpp>
#include <boxpp/validators/field/bool_field_validator.hpp>
#include <boxpp/validators/field/double_field_validator.hpp>
#include <boxpp/validators/field/field_validator_base.hpp>
#include <boxpp/validators/field/integer_enum_field_validator.hpp>
#include <boxpp/validators/field/integer_field_validator.hpp>
#include <boxpp/validators/field/json_field_validator.hpp>
#include <boxpp/validators/field/string_enum_field_validator.hpp>
#include <boxpp/validators/field/string_validator.hpp>
#include <boxpp/validators/field/uuid_field_validator.hpp>

// Object validators
#include <boxpp/validators/object/object_validator_base.hpp>
