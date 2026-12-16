# A boxpp service on Kubernetes, read from its spec: the cluster twin of
# docker/local-environment.
#
#   postgres: [ledger]   →  var.postgres["ledger"] (a managed database, made by the
#                           cloud stack); db/ledger/migrations applied by a Job
#   rabbitmq: [payments] →  a RabbitMQ in the cluster (../rabbitmq)
#   http: [public, admin]→  ports of the pods and of one ClusterIP Service
#
# The service runs as two Deployments from the same image and settings:
#
#   <prefix>        the HTTP servers and RabbitMQ consumers; scaled by a
#                   HorizontalPodAutoscaler between min_replicas and
#                   max_replicas on CPU; chron jobs off (base.chron_enabled)
#   <prefix>-chron  exactly one pod that runs the spec's chron jobs (only when
#                   the spec has some), so a job runs once, not once per replica.
#                   It is not behind the Service; it consumes RabbitMQ like the
#                   others.
#
# Rollouts are rolling updates (a new pod must be ready before an old one stops),
# after the migrations. Kinds this module doesn't host yet (mysql, redis,
# websocket, tgbot) fail the plan.

terraform {
  required_providers {
    kubernetes = { source = "hashicorp/kubernetes" }
    random     = { source = "hashicorp/random" }
  }
}

variable "service_dir" {
  description = "The service's folder (absolute): its spec and db/<resource>/migrations"
  type        = string
}

variable "namespace" {
  type = string
}

variable "image" {
  description = "The service image, e.g. registry.digitalocean.com/<registry>/ledger-service:<git sha>"
  type        = string
}

variable "image_pull_secret" {
  description = "The namespace's registry credentials secret, or null"
  type        = string
  default     = null
}

variable "postgres" {
  description = "Each spec postgres resource, by name: its settings entry (DbSettings, the service's user), and for one the service owns (db/<name>/migrations) the owner user's dbmate URL, an admin URL that may let the owner create tables, and the two users' names (digitalocean/postgres's outputs); a resource it doesn't own needs only `settings`"
  type = map(object({
    settings       = any
    migrations_url = optional(string)
    admin_url      = optional(string)
    database       = optional(string)
    owner          = optional(string)
    user           = optional(string)
  }))
  sensitive = true
}

variable "http_ports" {
  description = "Port of each resources.http server, by name; default: 9080, 9081, … in spec order"
  type        = map(number)
  default     = {}
}

variable "http_api_keys" {
  description = "API key of each resources.http server, by name; default: a random one (see the api_keys output)"
  type        = map(string)
  default     = {}
  sensitive   = true
}

variable "http_threads" {
  description = "Threads of each HTTP server in a pod"
  type        = number
  default     = 4
}

variable "http_keep_alive_requests" {
  description = "About how many requests a kept-alive HTTP connection serves before the pod closes it (keep_alive_requests), so clients reconnect and the Service spreads them over every pod, the ones the HPA adds included; null keeps connections open"
  type        = number
  default     = 1000
}

variable "service_settings" {
  description = "The service's own settings fields (its `settings: <Model>`'s, beside the resources' in the flat settings JSON); required then (the service refuses to start without them), null for a spec that names none. An example settings file may be passed whole: its `base` and resource keys are replaced by the generated ones"
  type        = any
  default     = null
}

variable "chron_pool_size" {
  description = "Each database's pool_size on the chron pod: it runs the jobs, not the traffic, so its connections are better spent on the API pods"
  type        = number
  default     = 4
}

variable "log_successful_requests" {
  description = "Log every request and 2xx answer (log_request, log_200): costs CPU and log volume at load"
  type        = bool
  default     = false
}

variable "health_path" {
  description = "Readiness and liveness probe path on the first HTTP server"
  type        = string
  default     = "/health"
}

variable "min_replicas" {
  type    = number
  default = 2
}

variable "max_replicas" {
  description = "The HPA's ceiling. Choose it from the database, not the nodes: past the database's limit, more pods only add connections"
  type        = number
  default     = 6
}

variable "cpu_target" {
  description = "The HPA adds pods when the pods' average CPU passes this percent of their request"
  type        = number
  default     = 70
}

variable "cpu_request" {
  description = "CPU each pod reserves; the HPA's percentages and the node autoscaler's packing are relative to it"
  type        = string
  default     = "500m"
}

variable "memory_request" {
  type    = string
  default = "64Mi"
}

variable "memory_limit" {
  type    = string
  default = "256Mi"
}

# --- the spec -------------------------------------------------------------------

module "spec" {
  source      = "../../spec"
  service_dir = var.service_dir
}

locals {
  resources = module.spec.resources
  prefix    = module.spec.kebab
  snake     = module.spec.snake

  http_ports = { for i, n in local.resources.http : n => lookup(var.http_ports, n, 9080 + i) }
  first_http = length(local.resources.http) > 0 ? local.http_ports[local.resources.http[0]] : null
}

check "spec" {
  assert {
    condition     = alltrue([for kind in ["mysql", "redis", "websocket", "tgbot"] : length(local.resources[kind]) == 0])
    error_message = "The spec declares a mysql, redis, websocket or tgbot resource; this module hosts http, postgres and rabbitmq only."
  }
}

resource "terraform_data" "postgres_given" {
  input = sort(local.resources.postgres)
  lifecycle {
    precondition {
      condition     = toset(local.resources.postgres) == toset(nonsensitive(keys(var.postgres)))
      error_message = "var.postgres must have an entry for each spec postgres resource (${join(", ", local.resources.postgres)}) and no other."
    }
  }
}

# --- resources ------------------------------------------------------------------

module "rabbitmq" {
  source    = "../rabbitmq"
  for_each  = toset(local.resources.rabbitmq)
  name      = each.key
  prefix    = local.prefix
  namespace = var.namespace
}

# Only the databases the service owns (db/<name>/migrations); another resource (a read replica) is
# just a settings entry.
module "migrations" {
  source         = "../migrations"
  for_each       = toset(module.spec.owned_databases.postgres)
  name           = each.key
  prefix         = local.prefix
  namespace      = var.namespace
  migrations_dir = "${var.service_dir}/db/${each.key}/migrations"
  url            = var.postgres[each.key].migrations_url
  admin_url      = var.postgres[each.key].admin_url
  owner          = nonsensitive(var.postgres[each.key].owner)
  user           = nonsensitive(var.postgres[each.key].user)
}

# --- settings ---------------------------------------------------------------------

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
  api_keys = { for n in local.resources.http : n => lookup(var.http_api_keys, n, random_password.http_api_key[n].result) }

  # The settings JSON is the service's settings model, flat: `base`, one key per declared resource
  # (`<name>_<kind>`, the generated <Name>SettingsBase) and the service's own fields (var.service_settings,
  # left out when null), the generated keys winning. keep_alive_requests is left out when null (the
  # settings refuse a null), merged in as a list so its number stays a number.
  http_settings = { for n in local.resources.http : "${n}_http" => merge({
    service_port  = local.http_ports[n]
    threads_count = var.http_threads
    jwt_hs512key  = random_password.jwt.result
    jwt_ttl       = 3600
    api_key       = local.api_keys[n]
    log_request   = var.log_successful_requests
    log_200       = var.log_successful_requests
    log_400       = true
    log_401       = true
    log_404       = true
    log_500       = true
  }, [for requests in [var.http_keep_alive_requests] : { keep_alive_requests = requests } if requests != null]...) }
  rmq_settings = { for n in local.resources.rabbitmq : "${n}_rmq" => module.rabbitmq[n].settings }

  # Terraform expands a list (`...`) only as a call's last argument: the service's own fields (none when
  # null) come first in the list, so the generated keys after them win.
  settings = merge(concat([for own in [var.service_settings] : own if own != null], [{
    base = {
      service_name       = local.snake
      crash_dumps_folder = "/app/crashes"
      logs_folder        = "/app/logs"
      chron_enabled      = false
    }
  }, local.http_settings, { for n in local.resources.postgres : "${n}_postgres" => var.postgres[n].settings }, local.rmq_settings])...)

  chron_settings = merge(local.settings, {
    base = merge(local.settings.base, { chron_enabled = true })
  }, { for n in local.resources.postgres : "${n}_postgres" => merge(var.postgres[n].settings, { pool_size = var.chron_pool_size }) })

  # Role → Deployment name. The settings are looked up apart: they hold the
  # database password, and a sensitive value can't drive for_each.
  roles = merge(
    { api = local.prefix },
    module.spec.has_chron ? { chron = "${local.prefix}-chron" } : {},
  )
  role_settings = {
    api   = local.settings
    chron = local.chron_settings
  }
}

resource "kubernetes_secret_v1" "settings" {
  for_each = local.roles
  metadata {
    name      = "${each.value}-settings"
    namespace = var.namespace
  }
  data = {
    "settings.json" = jsonencode(local.role_settings[each.key])
  }
}

# --- the service ------------------------------------------------------------------

resource "kubernetes_deployment_v1" "this" {
  for_each = local.roles

  metadata {
    name      = each.value
    namespace = var.namespace
    labels    = { app = local.prefix, role = each.key }
  }

  spec {
    # The HPA owns the api's replica count (ignore_changes below); the chron
    # Deployment is always one pod.
    replicas = each.key == "api" ? var.min_replicas : 1

    selector {
      match_labels = { app = local.prefix, role = each.key }
    }

    strategy {
      # api: start one new pod, wait until it is ready, stop one old pod.
      # chron: stop the old pod before the new one starts, so two never run jobs at once.
      type = each.key == "api" ? "RollingUpdate" : "Recreate"
      dynamic "rolling_update" {
        for_each = each.key == "api" ? [1] : []
        content {
          max_surge       = "1"
          max_unavailable = "0"
        }
      }
    }

    template {
      metadata {
        labels = { app = local.prefix, role = each.key }
        annotations = {
          # New settings roll the pods.
          "boxpp/settings-sha" = sha1(jsonencode(local.role_settings[each.key]))
          # New migrations too, so pods start after the Job that ran them.
          "boxpp/migrations" = join(",", [for m in module.migrations : m.applied])
        }
      }

      spec {
        termination_grace_period_seconds = 30

        dynamic "image_pull_secrets" {
          for_each = var.image_pull_secret == null ? [] : [var.image_pull_secret]
          content {
            name = image_pull_secrets.value
          }
        }

        # Spread the api pods over the nodes, so losing a node loses some of them.
        topology_spread_constraint {
          max_skew           = 1
          topology_key       = "kubernetes.io/hostname"
          when_unsatisfiable = "ScheduleAnyway"
          label_selector {
            match_labels = { app = local.prefix, role = each.key }
          }
        }

        container {
          name    = "service"
          image   = var.image
          command = ["/app/${local.snake}", "/app/config/settings.json"]

          dynamic "port" {
            for_each = local.http_ports
            content {
              name           = port.key
              container_port = port.value
            }
          }

          resources {
            requests = {
              cpu    = var.cpu_request
              memory = var.memory_request
            }
            # No CPU limit: a limit throttles a pod even when the node has idle
            # CPU, which shows up as latency. Memory is limited: a leak restarts
            # the pod instead of starving the node.
            limits = {
              memory = var.memory_limit
            }
          }

          dynamic "readiness_probe" {
            for_each = local.first_http == null ? [] : [1]
            content {
              http_get {
                path = var.health_path
                port = local.first_http
              }
              # Quick to take a busy pod out of the Service, quick to put it back.
              period_seconds    = 5
              timeout_seconds   = 3
              failure_threshold = 2
            }
          }

          dynamic "liveness_probe" {
            for_each = local.first_http == null ? [] : [1]
            content {
              http_get {
                path = var.health_path
                port = local.first_http
              }
              # Slower to give up than readiness: a restart is for a process that stopped
              # answering (a minute of silence), never for one that is merely busy, which
              # would take capacity away at the peak (Kubernetes' default timeout is 1s).
              initial_delay_seconds = 10
              period_seconds        = 10
              timeout_seconds       = 5
              failure_threshold     = 6
            }
          }

          lifecycle {
            # Kubernetes removes a stopping pod from the Service and sends SIGTERM
            # at the same moment; the pause lets the Service catch up before the
            # service stops accepting requests.
            pre_stop {
              exec {
                command = ["sleep", "5"]
              }
            }
          }

          volume_mount {
            name       = "settings"
            mount_path = "/app/config"
            read_only  = true
          }
          volume_mount {
            name       = "logs"
            mount_path = "/app/logs"
          }
          volume_mount {
            name       = "crashes"
            mount_path = "/app/crashes"
          }
        }

        volume {
          name = "settings"
          secret {
            secret_name = kubernetes_secret_v1.settings[each.key].metadata[0].name
          }
        }
        # The log files are a copy: the console is what `kubectl logs` and the
        # cluster's log collection read. Bounded, so they can't fill a node.
        volume {
          name = "logs"
          empty_dir {
            size_limit = "200Mi"
          }
        }
        volume {
          name = "crashes"
          empty_dir {
            size_limit = "200Mi"
          }
        }
      }
    }
  }

  lifecycle {
    ignore_changes = [spec[0].replicas]
  }

  depends_on = [module.migrations, module.rabbitmq]
}

resource "kubernetes_service_v1" "this" {
  metadata {
    name      = local.prefix
    namespace = var.namespace
  }
  spec {
    type     = "ClusterIP"
    selector = { app = local.prefix, role = "api" }
    dynamic "port" {
      for_each = local.http_ports
      content {
        name        = port.key
        port        = port.value
        target_port = port.value
      }
    }
  }
}

resource "kubernetes_horizontal_pod_autoscaler_v2" "this" {
  metadata {
    name      = local.prefix
    namespace = var.namespace
  }
  spec {
    min_replicas = var.min_replicas
    max_replicas = var.max_replicas

    scale_target_ref {
      api_version = "apps/v1"
      kind        = "Deployment"
      name        = kubernetes_deployment_v1.this["api"].metadata[0].name
    }

    metric {
      type = "Resource"
      resource {
        name = "cpu"
        target {
          type                = "Utilization"
          average_utilization = var.cpu_target
        }
      }
    }

    behavior {
      # Up fast: at most double the pods (or +2) a minute.
      scale_up {
        stabilization_window_seconds = 0
        select_policy                = "Max"
        policy {
          type           = "Percent"
          value          = 100
          period_seconds = 60
        }
        policy {
          type           = "Pods"
          value          = 2
          period_seconds = 60
        }
      }
      # Down slowly: only after 5 minutes below target, one pod a minute.
      scale_down {
        stabilization_window_seconds = 300
        select_policy                = "Min"
        policy {
          type           = "Pods"
          value          = 1
          period_seconds = 60
        }
      }
    }
  }
}

# A node drain (an upgrade, the node autoscaler removing a node) never takes
# the api below one ready pod.
resource "kubernetes_pod_disruption_budget_v1" "this" {
  metadata {
    name      = local.prefix
    namespace = var.namespace
  }
  spec {
    min_available = 1
    selector {
      match_labels = { app = local.prefix, role = "api" }
    }
  }
}

# --- outputs ----------------------------------------------------------------------

output "endpoints" {
  description = "The service's servers, inside the cluster"
  value       = { for n, p in local.http_ports : "http ${n}" => "http://${local.prefix}.${var.namespace}.svc.cluster.local:${p}" }
}

output "port_forward" {
  description = "Reach the servers from this machine"
  value       = "kubectl -n ${var.namespace} port-forward svc/${local.prefix} ${join(" ", [for p in values(local.http_ports) : tostring(p)])}"
}

output "rabbitmq_management" {
  value = { for n, m in module.rabbitmq : n => m.management }
}

output "api_keys" {
  value     = local.api_keys
  sensitive = true
}

output "settings" {
  description = "The settings the api pods run with"
  value       = local.settings
  sensitive   = true
}
