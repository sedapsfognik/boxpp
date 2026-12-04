"""boxpp's root primitives — what travels on the wire."""

# Root primitives: boxpp type → C++ type
PRIMITIVE_CPP = {
    "i8": "int8_t",
    "i16": "int16_t",
    "i32": "int32_t",
    "i64": "int64_t",
    "u8": "uint8_t",
    "u16": "uint16_t",
    "u32": "uint32_t",
    "u64": "uint64_t",
    "f32": "float",
    "f64": "double",
    "string": "std::string",
    "bool": "bool",
    "boolean": "bool",
}

INTEGER_PRIMITIVES = {"i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64"}
FLOAT_PRIMITIVES = {"f32", "f64"}
