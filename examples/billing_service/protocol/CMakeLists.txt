# =============================================================================
# billing_service protocol — YAML specs → generated code
# =============================================================================
#   spec/service/BillingService.yaml   the service: HTTP public|admin|callbacks, PostgreSQL, RabbitMQ, chron
#   spec/models/…, spec/enums/…        billing's models; providers/ holds the providers' API models
#   spec/clients/<Provider>Api.yaml    each provider's HTTP API, as a service spec: a client only
#   ../../ledger_service/protocol/spec imported: its models, enums and types, and its client
# One spec tree is composed in the build folder (cmake/BillingProtocol.cmake, docs/DESIGN.md §3).
# C++ namespace billing_api; the models are in the global namespace (boxpp's rule).
# =============================================================================
include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/BillingProtocol.cmake)

set(BILLING_COMPOSED_SPEC_DIR "${CMAKE_BINARY_DIR}/billing_spec")
billing_compose_spec(
    OUTPUT  ${BILLING_COMPOSED_SPEC_DIR}
    OWN     ${CMAKE_CURRENT_SOURCE_DIR}/spec
    IMPORTS ${CMAKE_CURRENT_SOURCE_DIR}/../../ledger_service/protocol/spec
)

boxpp_generate_protocol(
    NAMESPACE     billing_api
    SPEC_DIR      ${BILLING_COMPOSED_SPEC_DIR}
    GENERATED_DIR ${CMAKE_CURRENT_SOURCE_DIR}/generated
)

# The clients of the services billing calls: the ledger and every payment provider.
billing_generate_clients(
    TARGET        billing_clients
    SPEC_DIR      ${BILLING_COMPOSED_SPEC_DIR}
    GENERATED_DIR ${CMAKE_CURRENT_SOURCE_DIR}/generated
    NAMESPACE     billing_api
)
