# ledger_service on DigitalOcean, stack 2 of 2: what runs inside the cluster.
#
#   namespace `ledger`, the registry's pull credentials
#   the RabbitMQ `payments` (in the cluster), the `ledger` migrations (a Job)
#   Deployment ledger-service        2..6 pods, HPA on CPU, rolling updates
#   Deployment ledger-service-chron  1 pod: chron/reconcile runs there only
#   Service ledger-service           ClusterIP: reachable inside the cluster only
#
# It reads ../cloud's outputs (its state in the bucket) and the cluster's
# credentials from DigitalOcean on every run.
#
#   export DIGITALOCEAN_TOKEN=...
#   tools/boxpp-terraform -chdir=examples/ledger_service/infra/digitalocean/k8s init
#   tools/boxpp-terraform -chdir=examples/ledger_service/infra/digitalocean/k8s apply -var image_tag=<git sha>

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
    helm = {
      source  = "hashicorp/helm"
      version = "~> 3.0"
    }
    random = {
      source  = "hashicorp/random"
      version = "~> 3.6"
    }
  }
  # The state is in the Spaces bucket boxpp-terraform (never in git: it holds secrets), locked while a
  # run holds it. Another environment: init -backend-config="key=<environment>/ledger/k8s.tfstate".
  backend "s3" {
    bucket                      = "boxpp-terraform"
    key                         = "boxpp-staging/ledger/k8s.tfstate"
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
  description = "The ledger-service image tag in the registry: the git commit the CI workflow built"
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
  description = "At the CPU target a pod takes ~500 postings/s, and a 2 vCPU database ~1.5–2k/s (estimated): 6 leaves headroom for reads. Raise it with the database"
  type        = number
  default     = 6
}

module "cloud_state" {
  source = "../../../../../service/infra/modules/digitalocean/stack-state"
  key    = "${var.environment}/ledger/cloud.tfstate"
}

locals {
  cloud = module.cloud_state.outputs
}

provider "digitalocean" {} # DIGITALOCEAN_TOKEN

# The cluster's credentials, fresh on every run (DOKS tokens expire).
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

provider "helm" {
  kubernetes = local.kubernetes
}

resource "kubernetes_namespace_v1" "ledger" {
  metadata {
    name = "ledger"
  }
}

# Read-only credentials for the registry, as the namespace's pull secret.
resource "digitalocean_container_registry_docker_credentials" "this" {
  registry_name = local.cloud.registry_name
  write         = false
}

resource "kubernetes_secret_v1" "registry" {
  metadata {
    name      = "registry"
    namespace = kubernetes_namespace_v1.ledger.metadata[0].name
  }
  type = "kubernetes.io/dockerconfigjson"
  data = {
    ".dockerconfigjson" = digitalocean_container_registry_docker_credentials.this.docker_credentials
  }
}

module "ledger" {
  source            = "../../../../../service/infra/modules/kubernetes/service-environment"
  service_dir       = abspath("${path.module}/../../..")
  namespace         = kubernetes_namespace_v1.ledger.metadata[0].name
  image             = "${local.cloud.registry_endpoint}/ledger-service:${var.image_tag}"
  image_pull_secret = kubernetes_secret_v1.registry.metadata[0].name

  postgres = local.cloud.postgres

  # The ledger's own settings fields (LedgerSettings): the example settings, one place for every
  # environment; the module replaces its `base` and resource keys with the environment's.
  service_settings = jsondecode(file("${path.module}/../../../config/settings.example.json"))

  http_ports = {
    public = 9180
    admin  = 9181
  }

  # A thread waits on the database for most of a posting (network round trips), so a
  # pod needs as many threads as its database connections (the cloud stack's
  # instance_pool_size) for CPU, not waiting, to be what fills it.
  http_threads = 14

  # Measured locally: ~10 MiB of memory, ~0.45 CPU at ~700 postings/s with every
  # request logged. 500m per pod, scaled out at 70% of it.
  cpu_request    = "500m"
  memory_request = "64Mi"
  memory_limit   = "256Mi"
  cpu_target     = 70
  min_replicas   = var.min_replicas
  max_replicas   = var.max_replicas
}

output "endpoints" {
  value = module.ledger.endpoints
}

output "port_forward" {
  value = module.ledger.port_forward
}

output "rabbitmq_management" {
  value = module.ledger.rabbitmq_management
}

output "api_keys" {
  value     = module.ledger.api_keys
  sensitive = true
}
