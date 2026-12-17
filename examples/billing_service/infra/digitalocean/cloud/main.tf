# billing_service on DigitalOcean, stack 1 of 2: billing's own database, in the shared environment
# (examples/environment/digitalocean/cloud: the VPC, the DOKS cluster, the registry). A database per
# service (boxpp's rule): billing's PostgreSQL is its own managed cluster, <environment>-<resource>
# (boxpp-staging-billing), in the cluster's VPC, firewalled to the cluster, made from billing's spec
# (`postgres: [billing]`) by the same module the ledger's is.
#
# Stack 2 (../k8s) runs billing and the PSP emulator in the cluster. README.md in the folder above walks
# through it.
#
#   export DIGITALOCEAN_TOKEN=...   # or doctl's saved token
#   tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/cloud init
#   tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/cloud apply
#
# The environment's name, the cluster and the registry are read from its state in the bucket (var.environment).

terraform {
  required_version = ">= 1.10"
  required_providers {
    digitalocean = {
      source  = "digitalocean/digitalocean"
      version = "~> 2.40"
    }
  }

  # The state is in the Spaces bucket boxpp-terraform (never in git: it holds secrets), locked while a
  # run holds it. Another environment: init -backend-config="key=<environment>/billing/cloud.tfstate".
  backend "s3" {
    bucket                      = "boxpp-terraform"
    key                         = "boxpp-staging/billing/cloud.tfstate"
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

provider "digitalocean" {} # DIGITALOCEAN_TOKEN

variable "environment" {
  description = "The environment this runs in (examples/environment/digitalocean): where the other stacks' state is"
  type        = string
  default     = "boxpp-staging"
}

# A deposit is a dozen statements in a few transactions (the limit check reads the player's deposits, the
# rows, the at-least-once calls and their deliveries); the same plan as the ledger's, so a load test shows
# which of the two databases saturates first. db-s-1vcpu-2gb is enough for anything but a load test.
variable "database_size" {
  type    = string
  default = "db-s-2vcpu-4gb"
}

variable "database_version" {
  type    = string
  default = "18"
}

# Pods connect directly (PgBouncer on the database's own node slowed the ledger fourfold). Each pod's pool is
# sized for the database, not for its threads (the usual rule: about 2 x the database's cores of active
# connections): billing's requests hold a connection only for their statements, never while the outbox sends
# (docs/proposals/OUTBOX.md), so a request waits in billing for one rather than in PostgreSQL for a lock. At
# 22 a pod (66 for 3 pods, against 2 vCPUs) up to 44 sessions queued on LWLock:BufferContent at 70 flows/s, and
# a rollout's new pod was refused ("remaining connection slots are reserved").
variable "instance_pool_size" {
  description = "Each billing pod's database connections"
  type        = number
  default     = 4
}

module "environment_state" {
  source = "../../../../../service/infra/modules/digitalocean/stack-state"
  key    = "${var.environment}/environment/cloud.tfstate"
}

locals {
  environment = module.environment_state.outputs
}

module "spec" {
  source      = "../../../../../service/infra/modules/spec"
  service_dir = abspath("${path.module}/../../..")
}

module "postgres" {
  source                = "../../../../../service/infra/modules/digitalocean/postgres"
  for_each              = toset(module.spec.owned_databases.postgres)
  name                  = each.key
  cluster_name          = "${local.environment.name}-${replace(each.key, "_", "-")}"
  region                = local.environment.region
  vpc_id                = local.environment.vpc_id
  kubernetes_cluster_id = local.environment.cluster_id
  size                  = var.database_size
  client_pool_size      = var.instance_pool_size
  connect_through_pool  = false
  engine_version        = var.database_version
  # boxpp_outbox is a queue table: autovacuum looks every 10 s, not every minute.
  autovacuum_naptime = 10
}

output "cluster_name" {
  value = local.environment.cluster_name
}

output "registry_name" {
  value = local.environment.registry_name
}

output "registry_endpoint" {
  value = local.environment.registry_endpoint
}

output "postgres" {
  description = "Each database's connection, for ../k8s"
  sensitive   = true
  value = { for n, m in module.postgres : n => {
    settings       = m.settings
    migrations_url = m.migrations_url
    admin_url      = m.admin_url
    database       = m.database
    owner          = m.owner
    user           = m.user
  } }
}
