# What a boxpp service needs, read from its spec: the `resources:` block by
# kind, its names in kebab and snake case, and whether it has chron jobs.
# Nothing is created; the cloud and Kubernetes modules read the spec through
# this one, so the spec stays the only list of what a service needs.
#
#   module "spec" {
#     source      = "<boxpp>/service/infra/modules/spec"
#     service_dir = abspath("${path.module}/../../..")
#   }

variable "service_dir" {
  description = "The service's folder (absolute): protocol/spec/service/<Service>.yaml is found from it"
  type        = string
}

locals {
  spec_dir   = "${var.service_dir}/protocol/spec/service"
  spec_files = [for f in sort(fileset(local.spec_dir, "*.yaml")) : "${local.spec_dir}/${f}"]
  services   = [for f in local.spec_files : yamldecode(file(f)) if try(yamldecode(file(f)).type, "") == "service"]
  spec       = one(local.services)

  kinds     = ["http", "mysql", "postgres", "redis", "rabbitmq", "websocket", "tgbot"]
  resources = { for kind in local.kinds : kind => tolist(try(local.spec.resources[kind], [])) }
}

output "name" {
  description = "The spec's service name, e.g. LedgerService"
  value       = local.spec.name
}

output "kebab" {
  description = "ledger-service: containers, images, Kubernetes objects"
  value       = lower(replace(local.spec.name, "/([a-z0-9])([A-Z])/", "$1-$2"))
}

output "snake" {
  description = "ledger_service: the binary and the settings' service_name"
  value       = lower(replace(local.spec.name, "/([a-z0-9])([A-Z])/", "$${1}_$${2}")) # braces: "$1_" would name a group "1_"
}

output "resources" {
  description = "Every kind, with the names the spec declares for it (an empty list for a kind it doesn't use)"
  value       = local.resources
}

output "owned_databases" {
  description = "The postgres and mysql resources the service owns: those with db/<name>/migrations (the rest, a read replica or another service's database, the environment points somewhere)"
  value = {
    for kind in ["postgres", "mysql"] : kind => [
      for name in local.resources[kind] : name if length(fileset(var.service_dir, "db/${name}/migrations/*.sql")) > 0
    ]
  }
}

output "has_chron" {
  description = "Whether the spec declares chron jobs (chron/<name> keys)"
  value       = length([for key in keys(local.spec) : key if startswith(key, "chron/")]) > 0
}
