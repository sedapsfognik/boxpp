# =============================================================================
# billing_compose_spec() and billing_generate_clients()
# =============================================================================
# Two things boxpp_generate_protocol() doesn't do yet (docs/DESIGN.md, sections 3 and 4), written
# so they can move into boxpp's BoxppCodegen.cmake as they are:
#
#   billing_compose_spec(OUTPUT <dir> OWN <spec dir> IMPORTS <spec dir>...)
#     One spec tree from the protocol's own spec and the specs it imports: every models/, enums/
#     and types/ file of each, the own service/ as is, and every imported service/ spec moved to
#     clients/ (a service this protocol calls, never one it runs). A file two trees both have is a
#     configure error. Folders below the first level are flattened: an enum anywhere under enums/
#     lands in enums/, a model under models/<folder>/<sub>/ in models/<folder>/ (generated models
#     include enums as "enums/<Name>.hpp" and models by file name from their first-level folder, so a
#     deeper folder would not be found; names are global anyway). The source tree keeps its folders
#     (models/psps/<provider>/) for the reader; the generated code is flat. Every copied file is a configure dependency (configure_file), so a change
#     in an imported spec regenerates this protocol. <dir> must not be under a folder named
#     `generated` (boxpp's model index skips those).
#
#   billing_generate_clients(TARGET <library> SPEC_DIR <dir> GENERATED_DIR <dir> NAMESPACE <ns>)
#     The C++ client of every service spec in <SPEC_DIR>/clients/ (boxpp's cpp-client), compiled
#     into the STATIC <library>, linking service_protocol_validators.
# =============================================================================

function(billing_compose_spec)
    cmake_parse_arguments(ARG "" "OUTPUT;OWN" "IMPORTS" ${ARGN})
    file(REMOVE_RECURSE "${ARG_OUTPUT}")
    set(_seen "")

    # A spec file into the composed tree at <relative>; refuses a second file at the same place.
    macro(_billing_place _source _relative _origin)
        list(FIND _seen "${_relative}" _index)
        if(NOT _index EQUAL -1)
            message(FATAL_ERROR "[billing spec] ${_relative} is in two spec trees (the second: ${_origin}). Rename one.")
        endif()
        list(APPEND _seen "${_relative}")
        configure_file("${_source}" "${ARG_OUTPUT}/${_relative}" COPYONLY)
    endmacro()

    # The models of a tree, wherever they are under models/, by name: a model name is global.
    foreach(_tree ${ARG_OWN} ${ARG_IMPORTS})
        foreach(_kind models enums types)
            file(GLOB_RECURSE _files RELATIVE "${_tree}/${_kind}" "${_tree}/${_kind}/*.yaml")
            foreach(_file ${_files})
                # An imported service's own settings (its models/settings/) are its own, never a caller's:
                # they derive from its generated <Name>SettingsBase, which only its own build has.
                if(NOT _tree STREQUAL ARG_OWN AND _kind STREQUAL "models" AND _file MATCHES "^settings/")
                    continue()
                endif()
                get_filename_component(_name "${_file}" NAME)
                # Flatten (see the header): enums to the root, models to their first-level folder.
                set(_placed "${_file}")
                if(_kind STREQUAL "enums")
                    set(_placed "${_name}")
                elseif(_kind STREQUAL "models" AND _file MATCHES "^([^/]+)/[^/]+/")
                    set(_placed "${CMAKE_MATCH_1}/${_name}")
                endif()
                if(_kind STREQUAL "models")
                    # Two models with the same name in different folders are still one name.
                    list(FIND _seen "models-name/${_name}" _named)
                    if(NOT _named EQUAL -1 AND NOT _file MATCHES "^http_headers/")
                        message(FATAL_ERROR "[billing spec] the model ${_name} is in two spec trees (the second: ${_tree}). Rename one.")
                    endif()
                    list(APPEND _seen "models-name/${_name}")
                endif()
                _billing_place("${_tree}/${_kind}/${_file}" "${_kind}/${_placed}" "${_tree}")
            endforeach()
        endforeach()
    endforeach()

    # The own services, and the own client specs (third-party APIs).
    foreach(_kind service clients)
        file(GLOB_RECURSE _files RELATIVE "${ARG_OWN}/${_kind}" "${ARG_OWN}/${_kind}/*.yaml")
        foreach(_file ${_files})
            _billing_place("${ARG_OWN}/${_kind}/${_file}" "${_kind}/${_file}" "${ARG_OWN}")
        endforeach()
    endforeach()

    # The imported services: clients only.
    foreach(_tree ${ARG_IMPORTS})
        file(GLOB _files RELATIVE "${_tree}/service" "${_tree}/service/*.yaml")
        foreach(_file ${_files})
            _billing_place("${_tree}/service/${_file}" "clients/${_file}" "${_tree}")
        endforeach()
    endforeach()
endfunction()

function(billing_generate_clients)
    cmake_parse_arguments(ARG "" "TARGET;SPEC_DIR;GENERATED_DIR;NAMESPACE" "" ${ARGN})
    set(_out "${ARG_GENERATED_DIR}/cpp/clients")
    file(GLOB _client_specs "${ARG_SPEC_DIR}/clients/*.yaml")
    file(GLOB_RECURSE _model_specs "${ARG_SPEC_DIR}/models/*.yaml")
    set(_sources "")
    foreach(_spec ${_client_specs})
        get_filename_component(_name "${_spec}" NAME_WE)
        execute_process(
            COMMAND ${BOXPP_CLI} cpp-client ${_spec} -o ${_out} --list
            OUTPUT_VARIABLE _files
            RESULT_VARIABLE _listed
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(NOT _listed EQUAL 0)
            message(FATAL_ERROR "[billing clients] ${_name}: listing the C++ client files failed")
        endif()
        string(REPLACE "\n" ";" _files "${_files}")
        add_custom_command(
            OUTPUT ${_files}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${_out}
            COMMAND ${BOXPP_CLI} cpp-client ${_spec} -o ${_out} --models ${ARG_SPEC_DIR}/models --namespace ${ARG_NAMESPACE}
            DEPENDS ${BOXPP_CODEGEN_DEPENDS} ${_spec} ${_model_specs}
            COMMENT "[billing clients] Generating the C++ client of ${_name}"
        )
        foreach(_file ${_files})
            if(_file MATCHES "\\.cpp$")
                list(APPEND _sources ${_file})
            endif()
        endforeach()
    endforeach()
    set_source_files_properties(${_sources} PROPERTIES GENERATED TRUE)
    add_library(${ARG_TARGET} STATIC ${_sources})
    target_include_directories(${ARG_TARGET} PUBLIC "${ARG_GENERATED_DIR}/cpp/clients")
    # The at-least-once forms and senders use boxpp's outbox interfaces and models; billing links
    # boxpp::service, which defines the rest.
    target_link_libraries(${ARG_TARGET} PUBLIC service_protocol_validators boxpp::core boxpp_service_models)
    target_include_directories(${ARG_TARGET} PUBLIC $<TARGET_PROPERTY:boxpp_service,INTERFACE_INCLUDE_DIRECTORIES>)
    add_dependencies(${ARG_TARGET} service_protocol_codegen)
    set_target_properties(${ARG_TARGET} PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 8)
endfunction()
