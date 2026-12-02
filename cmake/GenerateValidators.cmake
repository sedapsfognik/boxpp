# Helper script to generate validators for all YAML files in a directory
# Usage: cmake -DSCRIPT=... -DSPEC_DIR=... -DOUTPUT_DIR=... -P GenerateValidators.cmake

file(GLOB YAML_FILES "${SPEC_DIR}/*.yaml")

foreach(YAML_FILE ${YAML_FILES})
    get_filename_component(MODEL_NAME ${YAML_FILE} NAME)
    message(STATUS "Generating validator for ${MODEL_NAME}")
    execute_process(
        COMMAND python3 ${SCRIPT} ${YAML_FILE} ${OUTPUT_DIR}
        RESULT_VARIABLE RESULT
    )
    if(NOT RESULT EQUAL 0)
        message(FATAL_ERROR "Failed to generate validator for ${MODEL_NAME}")
    endif()
endforeach()
