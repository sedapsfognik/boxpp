# =============================================================================
# demo_service protocol — YAML specs → generated code
# =============================================================================
# A project's protocol is a folder of specs plus one call. Generated code lands
# in generated/ next to spec/ (ignored here; a real project may commit it).
#   spec/service/DemoService.yaml      the service: one endpoint per transport
#   spec/models/…                      request/response models
# Targets: DemoService_generated_code, service_protocol_codegen, …
# =============================================================================
boxpp_generate_protocol(
    NAMESPACE     demo
    SPEC_DIR      ${CMAKE_CURRENT_SOURCE_DIR}/spec
    GENERATED_DIR ${CMAKE_CURRENT_SOURCE_DIR}/generated
)
