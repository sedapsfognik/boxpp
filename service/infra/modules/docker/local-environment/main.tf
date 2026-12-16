# A boxpp service's whole local environment, read from its spec.
#
# The service spec's `resources:` block is the only list of what the service
# needs. This module reads it (yamldecode — nothing is generated) and creates,
# on one Docker network:
#
#   postgres: [notes]  →  a PostgreSQL container `notes`, db/notes/migrations applied
#                         (a resource with no db/<name>/ folder: database_aliases says whose it is)
#   mysql:    [audit]  →  a MySQL container `audit`, db/audit/migrations applied
#   redis:    [cache]  →  a Redis container `cache`
#   rabbitmq: [bus]    →  a RabbitMQ container `bus`
#   http / websocket   →  ports of the service's own servers
#   tgbot              →  a bot entry for each token given
#
# then renders the service's settings from those resources (entry names are the
# spec's names) and runs the service image with them. Adding `redis: [sessions]`
# to the spec is all it takes to get a second Redis on the next apply.
#
#   module "local" {
#     source      = "<boxpp>/service/infra/modules/docker/local-environment"
#     service_dir = abspath("${path.module}/../..")
#   }

terraform {
  required_providers {
    docker = { source = "kreuzwerker/docker" }
    random = { source = "hashicorp/random" }
  }
}

variable "service_dir" {
  description = "The service's folder (absolute): protocol/spec/service/<Service>.yaml and db/<resource>/migrations are found from it"
  type        = string
}

variable "image" {
  description = "The service image; default: the service name in kebab case, e.g. demo-service:latest"
  type        = string
  default     = null
}

variable "command" {
  description = "The service's command line; default: /app/<service_name> /app/config/settings.json"
  type        = list(string)
  default     = null
}

variable "prefix" {
  description = "Container name prefix; default: the service name in kebab case"
  type        = string
  default     = null
}

variable "http_ports" {
  description = "Port of each resources.http server, by name; default: 9080, 9081, … in spec order"
  type        = map(number)
  default     = {}
}

variable "websocket_ports" {
  description = "Port of each resources.websocket server, by name; default: 9002, 9003, … in spec order"
  type        = map(number)
  default     = {}
}

variable "http_api_keys" {
  description = "API key of each resources.http server, by name; default: a random one (see the api_keys output)"
  type        = map(string)
  default     = {}
  sensitive   = true
}

variable "tgbot_tokens" {
  description = "Token of each resources.tgbot bot, by name. A declared bot without a token gets no settings entry, so the service refuses to start, naming it."
  type        = map(string)
  default     = {}
  sensitive   = true
}

variable "database_aliases" {
  description = "A postgres or mysql resource the service doesn't own (no db/<name>/ folder: a read replica, another service's database), by name: the owned resource whose database it is here (a replica, locally, is its primary itself)"
  type        = map(string)
  default     = {}
}

variable "service_settings" {
  description = "The service's own settings fields (its `settings: <Model>`'s, beside the resources' in the flat settings JSON); required then (the service refuses to start without them), null for a spec that names none. An example settings file may be passed whole: its `base` and resource keys are replaced by the generated ones"
  type        = any
  default     = null
}

variable "health_check" {
  description = "Docker healthcheck the apply waits on; default: any HTTP answer from the first HTTP server; [] for none"
  type        = list(string)
  default     = null
}

# --- the spec -------------------------------------------------------------------

locals {
  spec_dir   = "${var.service_dir}/protocol/spec/service"
  spec_files = [for f in sort(fileset(local.spec_dir, "*.yaml")) : "${local.spec_dir}/${f}"]
  services   = [for f in local.spec_files : yamldecode(file(f)) if try(yamldecode(file(f)).type, "") == "service"]
  spec       = one(local.services)

  kinds     = ["http", "mysql", "postgres", "redis", "rabbitmq", "websocket", "tgbot"]
  resources = { for kind in local.kinds : kind => tolist(try(local.spec.resources[kind], [])) }
  sql       = concat(local.resources.postgres, local.resources.mysql)
  # The databases the service owns: those with migrations. The others are aliases (var.database_aliases).
  owned   = [for n in local.sql : n if length(fileset(var.service_dir, "db/${n}/migrations/*.sql")) > 0]
  unowned = [for n in local.sql : n if !contains(local.owned, n)]

  # DemoService → demo-service (containers, image) / demo_service (binary, service_name)
  kebab  = lower(replace(local.spec.name, "/([a-z0-9])([A-Z])/", "$1-$2"))
  snake  = lower(replace(local.spec.name, "/([a-z0-9])([A-Z])/", "$${1}_$${2}")) # braces: "$1_" would name a group "1_"
  prefix = coalesce(var.prefix, local.kebab)

  http_ports      = { for i, n in local.resources.http : n => lookup(var.http_ports, n, 9080 + i) }
  websocket_ports = { for i, n in local.resources.websocket : n => lookup(var.websocket_ports, n, 9002 + i) }
}

check "spec" {
  assert {
    condition     = length(local.sql) == length(distinct(local.sql))
    error_message = "A postgres and a mysql resource share a name; each database needs its own db/<name>/ folder."
  }
  assert {
    condition     = alltrue([for n in local.unowned : contains(local.owned, lookup(var.database_aliases, n, ""))])
    error_message = "A postgres or mysql resource with no db/<name>/migrations needs database_aliases[<name>] naming an owned one."
  }
}

resource "docker_network" "this" {
  name = "${local.prefix}-local"
}

# --- resources ------------------------------------------------------------------

module "postgres" {
  source   = "../postgres"
  for_each = toset([for n in local.resources.postgres : n if contains(local.owned, n)])
  name     = each.key
  prefix   = local.prefix
  network  = docker_network.this.name
}

module "mysql" {
  source   = "../mysql"
  for_each = toset([for n in local.resources.mysql : n if contains(local.owned, n)])
  name     = each.key
  prefix   = local.prefix
  network  = docker_network.this.name
}

module "redis" {
  source   = "../redis"
  for_each = toset(local.resources.redis)
  name     = each.key
  prefix   = local.prefix
  network  = docker_network.this.name
}

module "rabbitmq" {
  source   = "../rabbitmq"
  for_each = toset(local.resources.rabbitmq)
  name     = each.key
  prefix   = local.prefix
  network  = docker_network.this.name
}

# Each database's migrations, once the database is healthy.
module "migrations" {
  source         = "../migrations"
  for_each       = toset(local.owned)
  name           = each.key
  prefix         = local.prefix
  network        = docker_network.this.name
  url            = try(module.postgres[each.key].migrations_url, module.mysql[each.key].migrations_url)
  migrations_dir = "${var.service_dir}/db/${each.key}/migrations"
}

# --- the service ------------------------------------------------------------------

resource "random_password" "jwt" {
  length  = 48
  special = false
}

resource "random_password" "http_api_key" {
  for_each = toset(local.resources.http)
  length   = 32
  special  = false
}

locals {
  http_logging = {
    log_request = true
    log_200     = true
    log_400     = true
    log_401     = true
    log_404     = true
    log_500     = true
  }

  api_keys = { for n in local.resources.http : n => lookup(var.http_api_keys, n, random_password.http_api_key[n].result) }

  # The settings JSON is the service's settings model, flat: `base`, one key per declared resource
  # (`<name>_<kind>`, the generated <Name>SettingsBase) and the service's own fields (var.service_settings,
  # left out when null: the settings refuse a null). The generated keys win over the service's, so an
  # example settings file may be passed whole.
  resource_settings = merge(
    { for n in local.resources.http : "${n}_http" => merge(local.http_logging, {
      service_port  = local.http_ports[n]
      threads_count = 4
      jwt_hs512key  = random_password.jwt.result
      jwt_ttl       = 3600
      api_key       = local.api_keys[n]
    }) },
    { for n in local.resources.websocket : "${n}_ws" => {
      host          = "0.0.0.0"
      port          = local.websocket_ports[n]
      tls           = false
      threads_count = 4
    } },
    { for n in local.resources.postgres : "${n}_postgres" => module.postgres[lookup(var.database_aliases, n, n)].settings },
    { for n in local.resources.mysql : "${n}_mysql" => module.mysql[lookup(var.database_aliases, n, n)].settings },
    { for n in local.resources.redis : "${n}_redis" => module.redis[n].settings },
    { for n in local.resources.rabbitmq : "${n}_rmq" => module.rabbitmq[n].settings },
    { for n in local.resources.tgbot : "${n}_tg_bot" => {
      token           = var.tgbot_tokens[n]
      polling_timeout = 30
      log_commands    = true
      log_messages    = true
    } if contains(keys(var.tgbot_tokens), n) },
  )
  # Terraform expands a list (`...`) only as a call's last argument: the service's own fields (none when
  # null) come first in the list, so the generated keys after them win.
  settings = merge(concat([for own in [var.service_settings] : own if own != null], [{
    base = {
      service_name       = local.snake
      crash_dumps_folder = "/app/crashes"
      logs_folder        = "/app/logs"
    }
  }, local.resource_settings])...)

  first_http   = length(local.resources.http) > 0 ? local.http_ports[local.resources.http[0]] : null
  default_ping = local.first_http == null ? null : ["CMD-SHELL", "curl -s -o /dev/null http://localhost:${local.first_http}/"]
  health_check = var.health_check == null ? local.default_ping : (length(var.health_check) == 0 ? null : var.health_check)
}

module "service" {
  source       = "../service"
  name         = "${local.prefix}-service"
  image        = coalesce(var.image, "${local.kebab}:latest")
  command      = coalesce(var.command, ["/app/${local.snake}", "/app/config/settings.json"])
  network      = docker_network.this.name
  settings     = local.settings
  ports        = concat(values(local.http_ports), values(local.websocket_ports))
  health_check = local.health_check
  after        = [for m in module.migrations : m.applied]
}

# --- outputs ----------------------------------------------------------------------

output "resources" {
  description = "What the spec declares, by kind"
  value       = { for kind, names in local.resources : kind => names if length(names) > 0 }
}

output "endpoints" {
  description = "The service's own servers on this machine"
  value = merge(
    { for n, p in local.http_ports : "http ${n}" => "http://localhost:${p}" },
    { for n, p in local.websocket_ports : "websocket ${n}" => "ws://localhost:${p}" },
  )
}

output "database_ports" {
  description = "Each resource's port on this machine, for tools (credentials: the settings output)"
  value = merge(
    { for n, m in module.postgres : "postgres ${n}" => m.host_port },
    { for n, m in module.mysql : "mysql ${n}" => m.host_port },
    { for n, m in module.redis : "redis ${n}" => m.host_port },
  )
}

output "rabbitmq_management" {
  value = { for n, m in module.rabbitmq : n => m.management_url }
}

output "migrations" {
  description = "The migrations applied to each database"
  value       = { for n, m in module.migrations : n => m.versions }
}

output "api_keys" {
  value     = local.api_keys
  sensitive = true
}

output "settings" {
  description = "The settings the service runs with"
  value       = local.settings
  sensitive   = true
}
