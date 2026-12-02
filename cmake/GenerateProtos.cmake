# Helper script to generate .proto files for all YAML files in a directory
# Usage: cmake -DSCRIPT=... -DSPEC_DIR=... -DOUTPUT_DIR=... -DPROTOC=... -P GenerateProtos.cmake

# Discover all YAML files in the spec directory
file(GLOB YAML_FILES "${SPEC_DIR}/*.yaml")

foreach(YAML_FILE ${YAML_FILES})
    get_filename_component(MODEL_NAME ${YAML_FILE} NAME_WE)
    
    message(STATUS "Generating .proto for ${MODEL_NAME}")
    
    # Generate .proto file from YAML (without --emit-refs, using imports instead)
    execute_process(
        COMMAND python3 ${SCRIPT} ${YAML_FILE} ${OUTPUT_DIR}
                --package boxpp.testproto
                --syntax proto2
                --spec-dir ${SPEC_DIR}
        RESULT_VARIABLE RESULT
    )
    if(NOT RESULT EQUAL 0)
        message(FATAL_ERROR "Failed to generate .proto for ${MODEL_NAME}")
    endif()
endforeach()

# Compile all generated .proto files with protoc
file(GLOB PROTO_FILES "${OUTPUT_DIR}/*.proto")
foreach(PROTO_FILE ${PROTO_FILES})
    get_filename_component(PROTO_NAME ${PROTO_FILE} NAME)
    message(STATUS "Compiling ${PROTO_NAME} with protoc")
    execute_process(
        COMMAND ${PROTOC}
                --cpp_out=${OUTPUT_DIR}
                -I${OUTPUT_DIR}
                ${PROTO_FILE}
        RESULT_VARIABLE PROTOC_RESULT
    )
    if(NOT PROTOC_RESULT EQUAL 0)
        message(FATAL_ERROR "Failed to compile ${PROTO_NAME} with protoc")
    endif()
endforeach()
