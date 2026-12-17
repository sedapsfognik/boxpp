# billing_service on DigitalOcean, stack 2 of 2: billing and the PSP emulator in the environment's cluster.
#
#   namespace billing
#     billing-service (+ -chron)    boxpp's service-environment module, from billing's spec, as the ledger
#                                   is: its RabbitMQ `events`, migrations Job, HPA; its ClusterIP Service
#                                   on 9280 (public), 9281 (admin), 9282 (callbacks)
#     psp-emulator                  tests/psp_emulator: the payment providers, account_service and the
#                                   exchange-rate API billing calls, one replica (it keeps payments in memory)
#     billing-service-seed          tests/load/seed.sql, after the migrations
#     secret billing-load           the keys the load test's Job reads (tests/load/run.sh)
#
# Billing calls the ledger at its in-cluster Service (ledger-service.ledger.svc.cluster.local), with the
# keys the ledger's k8s stack made, read from that stack's state in the bucket: the two services are deployed apart
# and connected by their outputs. The PSPs' settings (psps.json.tftpl) are rendered once for both billing
# and the PSP emulator, with secrets and P2Pay's key pair made here.
#
#   tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/k8s init
#   tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/k8s apply -var image_tag=<git sha>

terraform {
  required_version = ">= 1.10"
  required_providers {
    digitalocean = {
      source  = "digitalocean/digitalocean"
      version = "~> 2.40"
    }
    kubernetes = {
      source  = "hashicorp/kubernetes"
      version = "~> 2.35"
    }
    random = {
      source  = "hashicorp/random"
      version = "~> 3.6"
    }
    tls = {
      source  = "hashicorp/tls"
      version = "~> 4.0"
    }
  }

  # The state is in the Spaces bucket boxpp-terraform (never in git: it holds secrets), locked while a
  # run holds it. Another environment: init -backend-config="key=<environment>/billing/k8s.tfstate".
  backend "s3" {
    bucket                      = "boxpp-terraform"
    key                         = "boxpp-staging/billing/k8s.tfstate"
    region                      = "fra1"
    endpoints                   = { s3 = "https://fra1.digitaloceanspaces.com" }
    use_lockfile                = true
    skip_credentials_validation = true
    skip_requesting_account_id  = true
    skip_metadata_api_check     = true
    skip_region_validation      = true
    skip_s3_checksum            = true
  }
}

variable "image_tag" {
  description = "The billing-service and psp-emulator image tags in the registry: the git commit the CI workflow built"
  type        = string
}

variable "environment" {
  description = "The environment this runs in (examples/environment/digitalocean): where the other stacks' state is"
  type        = string
  default     = "boxpp-staging"
}

variable "min_replicas" {
  type    = number
  default = 2
}

variable "max_replicas" {
  description = "Billing's pods share the cluster's nodes (three at most: the account's Droplet limit) with the ledger's, the PSP emulator and k6"
  type        = number
  default     = 3
}

variable "http_threads" {
  description = "Threads of each of billing's HTTP servers in a pod. 16 collapsed at 25 flows/s (the public server's /health timed out behind blocked threads, so Kubernetes took the pods out); 48 kept it serving (PR #26)"
  type        = number
  default     = 48
}

variable "psp_emulator_behaviour" {
  description = "The PSP emulator's `behaviour` (tests/psp_emulator/README.md): delays, declines, repeats, pending statuses"
  type        = any
  default = {
    webhook_delay_ms      = 300
    webhook_jitter_ms     = 200
    step_delay_ms         = 150
    decline_percent       = 5
    duplicate_percent     = 5
    intermediate_statuses = { fourbill = false } # FourBill's pending nudge hits billing's bug 7 (PR #26, F1)
  }
}

module "cloud_state" {
  source = "../../../../../service/infra/modules/digitalocean/stack-state"
  key    = "${var.environment}/billing/cloud.tfstate"
}

module "ledger_state" {
  source = "../../../../../service/infra/modules/digitalocean/stack-state"
  key    = "${var.environment}/ledger/k8s.tfstate"
}

locals {
  cloud  = module.cloud_state.outputs
  ledger = module.ledger_state.outputs
  images = jsondecode(file("${path.module}/../../../../../service/infra/images.json"))
}

provider "digitalocean" {} # DIGITALOCEAN_TOKEN

data "digitalocean_kubernetes_cluster" "this" {
  name = local.cloud.cluster_name
}

locals {
  kubernetes = {
    host                   = data.digitalocean_kubernetes_cluster.this.endpoint
    token                  = data.digitalocean_kubernetes_cluster.this.kube_config[0].token
    cluster_ca_certificate = base64decode(data.digitalocean_kubernetes_cluster.this.kube_config[0].cluster_ca_certificate)
  }
}

provider "kubernetes" {
  host                   = local.kubernetes.host
  token                  = local.kubernetes.token
  cluster_ca_certificate = local.kubernetes.cluster_ca_certificate
}

resource "kubernetes_namespace_v1" "billing" {
  metadata {
    name = "billing"
  }
}

locals {
  namespace = kubernetes_namespace_v1.billing.metadata[0].name
}

resource "digitalocean_container_registry_docker_credentials" "this" {
  registry_name = local.cloud.registry_name
  write         = false
}

resource "kubernetes_secret_v1" "registry" {
  metadata {
    name      = "registry"
    namespace = local.namespace
  }
  type = "kubernetes.io/dockerconfigjson"
  data = {
    ".dockerconfigjson" = digitalocean_container_registry_docker_credentials.this.docker_credentials
  }
}

# --- the PSPs' settings, one rendering for billing and the PSP emulator ---------------------------------

resource "random_password" "psps" {
  length  = 24
  special = false
}

resource "random_password" "account_service" {
  length  = 32
  special = false
}

resource "random_password" "exchange_rates" {
  length  = 32
  special = false
}

# P2Pay signs its webhooks with ECDSA: the PSP emulator holds the private half, billing the public one.
resource "tls_private_key" "p2pay" {
  algorithm   = "ECDSA"
  ecdsa_curve = "P256"
}

locals {
  psp_emulator_url = "http://psp-emulator.${local.namespace}.svc.cluster.local:9300"
  callbacks_url    = "http://billing-service.${local.namespace}.svc.cluster.local:9282"

  psps = jsondecode(templatefile("${path.module}/../../../tests/load/psps.json.tftpl", {
    psp_emulator     = local.psp_emulator_url
    callbacks        = local.callbacks_url
    secret           = random_password.psps.result
    p2pay_public_key = jsonencode(tls_private_key.p2pay.public_key_pem)
  }))
}

# --- billing ------------------------------------------------------------------------------------------

module "billing" {
  source            = "../../../../../service/infra/modules/kubernetes/service-environment"
  service_dir       = abspath("${path.module}/../../..")
  namespace         = local.namespace
  image             = "${local.cloud.registry_endpoint}/billing-service:${var.image_tag}"
  image_pull_secret = kubernetes_secret_v1.registry.metadata[0].name

  postgres = local.cloud.postgres

  # Billing's own settings fields (BillingSettings): the example settings, then where the services it
  # calls are. The ledger at its Service, with its keys; account_service and the exchange-rate API are the
  # PSP emulator's; the global limits are per player, and a load-test player makes one flow.
  service_settings = merge(jsondecode(file("${path.module}/../../../config/settings.example.json")), {
    ledger_admin             = { base_url = local.ledger.endpoints["http admin"], api_key = local.ledger.api_keys.admin, timeout = 10000 }
    ledger_public            = { base_url = local.ledger.endpoints["http public"], api_key = local.ledger.api_keys.public, timeout = 10000 }
    account_service          = { base_url = "${local.psp_emulator_url}/account", api_key = random_password.account_service.result, timeout = 5000 }
    exchange_rates           = { base_url = "${local.psp_emulator_url}/exchange", api_key = random_password.exchange_rates.result, timeout = 5000 }
    psps                     = local.psps
    global_deposit_limits    = { daily = 100000000000, weekly = 100000000000, monthly = 100000000000 }
    global_withdrawal_limits = { daily = 100000000000, weekly = 100000000000, monthly = 100000000000 }
  })

  http_ports = {
    public    = 9280
    admin     = 9281
    callbacks = 9282
  }

  # A request waits on the database, the ledger, account_service and the PSPs for most of its time, and
  # Pistache pins a connection to one thread: a thread blocked on a deposit's calls stalls the others on it.
  http_threads = var.http_threads

  # Requests reserve scheduling room only (no CPU limit: a pod uses the node's idle CPU). The third node
  # has ~1.5 CPU free after DigitalOcean's daemons, for billing's two API pods, its chron pod and k6.
  cpu_request    = "300m"
  memory_request = "64Mi"
  memory_limit   = "256Mi"
  cpu_target     = 70
  min_replicas   = var.min_replicas
  max_replicas   = var.max_replicas
}

# --- the PSP emulator -----------------------------------------------------------------------------------

locals {
  events = module.billing.settings["events_rmq"]
  psp_emulator_settings = {
    port                    = 9300
    billing_callbacks       = local.callbacks_url
    public_url              = local.psp_emulator_url
    account_service_api_key = random_password.account_service.result
    exchange_rates_api_key  = random_password.exchange_rates.result
    psps                    = local.psps
    p2pay_private_key       = tls_private_key.p2pay.private_key_pem
    behaviour               = var.psp_emulator_behaviour
    events = {
      url      = "amqp://${local.events.username}:${urlencode(local.events.password)}@${local.events.host}:${local.events.port}/"
      exchange = jsondecode(file("${path.module}/../../../config/settings.example.json")).events_exchange
    }
  }
}

resource "kubernetes_secret_v1" "psp_emulator" {
  metadata {
    name      = "psp-emulator-settings"
    namespace = local.namespace
  }
  data = {
    "settings.json" = jsonencode(local.psp_emulator_settings)
  }
}

resource "kubernetes_deployment_v1" "psp_emulator" {
  metadata {
    name      = "psp-emulator"
    namespace = local.namespace
    labels    = { app = "psp-emulator" }
  }
  spec {
    replicas = 1
    strategy {
      type = "Recreate"
    }
    selector {
      match_labels = { app = "psp-emulator" }
    }
    template {
      metadata {
        labels      = { app = "psp-emulator" }
        annotations = { "boxpp/settings-sha" = sha1(jsonencode(local.psp_emulator_settings)) }
      }
      spec {
        image_pull_secrets {
          name = kubernetes_secret_v1.registry.metadata[0].name
        }
        container {
          name  = "psp-emulator"
          image = "${local.cloud.registry_endpoint}/psp-emulator:${var.image_tag}"
          port {
            name           = "http"
            container_port = 9300
          }
          resources {
            # ~0.15 CPU at 25 flows/s; the cluster is at its three nodes, so what a pod requests is room a
            # rollout's extra pod can't have (no CPU limit: it uses what's idle).
            requests = { cpu = "200m", memory = "128Mi" }
            limits   = { memory = "512Mi" }
          }
          readiness_probe {
            http_get {
              path = "/health"
              port = 9300
            }
            period_seconds = 5
          }
          volume_mount {
            name       = "settings"
            mount_path = "/config"
            read_only  = true
          }
        }
        volume {
          name = "settings"
          secret {
            secret_name = kubernetes_secret_v1.psp_emulator.metadata[0].name
          }
        }
      }
    }
  }
}

resource "kubernetes_service_v1" "psp_emulator" {
  metadata {
    name      = "psp-emulator"
    namespace = local.namespace
  }
  spec {
    type     = "ClusterIP"
    selector = { app = "psp-emulator" }
    port {
      name        = "http"
      port        = 9300
      target_port = 9300
    }
  }
}

# The resources were named `emulator` before; a stack applied then keeps them, renamed.
moved {
  from = kubernetes_secret_v1.emulator
  to   = kubernetes_secret_v1.psp_emulator
}

moved {
  from = kubernetes_deployment_v1.emulator
  to   = kubernetes_deployment_v1.psp_emulator
}

moved {
  from = kubernetes_service_v1.emulator
  to   = kubernetes_service_v1.psp_emulator
}

# --- the load test's data and keys ------------------------------------------------------------------------

locals {
  seed = file("${path.module}/../../../tests/load/seed.sql")
}

resource "kubernetes_config_map_v1" "seed" {
  metadata {
    name      = "billing-service-seed"
    namespace = local.namespace
  }
  data = { "seed.sql" = local.seed }
}

resource "kubernetes_secret_v1" "seed" {
  metadata {
    name      = "billing-service-seed"
    namespace = local.namespace
  }
  data = { DATABASE_URL = local.cloud.postgres["billing"].migrations_url }
}

# The migrations' owner adds the load test's rows once the migrations made the tables.
resource "kubernetes_job_v1" "seed" {
  metadata {
    name      = "billing-service-seed-${substr(sha1(local.seed), 0, 10)}"
    namespace = local.namespace
  }
  spec {
    backoff_limit = 2
    template {
      metadata {}
      spec {
        restart_policy = "Never"
        container {
          name    = "seed"
          image   = local.images.postgres
          command = ["sh", "-c", "psql \"$DATABASE_URL\" -v ON_ERROR_STOP=1 -f /seed/seed.sql"]
          env_from {
            secret_ref {
              name = kubernetes_secret_v1.seed.metadata[0].name
            }
          }
          volume_mount {
            name       = "seed"
            mount_path = "/seed"
            read_only  = true
          }
        }
        volume {
          name = "seed"
          config_map {
            name = kubernetes_config_map_v1.seed.metadata[0].name
          }
        }
      }
    }
  }
  wait_for_completion = true
  timeouts {
    create = "5m"
  }
  depends_on = [module.billing]
}

resource "kubernetes_secret_v1" "load" {
  metadata {
    name      = "billing-load"
    namespace = local.namespace
  }
  data = {
    public        = module.billing.api_keys["public"]
    admin         = module.billing.api_keys["admin"]
    ledger_public = local.ledger.api_keys.public
  }
}

output "endpoints" {
  value = merge(module.billing.endpoints, { "psp emulator" = local.psp_emulator_url })
}

output "port_forward" {
  value = module.billing.port_forward
}

output "api_keys" {
  value     = module.billing.api_keys
  sensitive = true
}
