#pragma once

namespace boxpp
{

/// How a validated Model is written through a Writer: declared here, specialised per model
/// by the generated ProtobufBindings.hpp (Model, ProtobufMessageWriter).
template<typename Model, typename Writer>
struct ModelWriterBinding;

} // namespace boxpp
