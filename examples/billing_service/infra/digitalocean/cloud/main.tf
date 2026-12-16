# billing_service on DigitalOcean, stack 1 of 2: billing's own database, in the environment the ledger's
# cloud stack made (examples/ledger_service/infra/digitalocean/cloud: the VPC, the DOKS cluster, the
# registry). A database per service (boxpp's rule): billing's PostgreSQL is its own managed cluster, in the
# cluster's VPC, firewalled to the cluster, made from billing's spec (`postgres: [billing]`) by the same
# module the ledger's is.
#
# Stack 2 (../k8s) runs billing and the PSP emulator in the cluster. README.md in the folder above walks
# through it.
#
#   export DIGITALOCEAN_TOKEN=...   # or doctl's saved token
#   tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/cloud init
#   tools/boxpp-terraform -chdir=examples/billing_service/infra/digitalocean/cloud apply
#
# The cluster and the registry are read from the ledger's cloud state (var.ledger_cloud_state).

terraform {
  required_version = ">= 1.6"
  required_providers {
    digitalocean = {
      source  = "digitalocean/digitalocean"
      version = "~> 2.40"
    }
  }

  # The state holds the database passwords: never commit it.
}

provider "digitalocean" {} # DIGITALOCEAN_TOKEN

variable "ledger_cloud_state" {
  description = "The ledger's cloud stack's state: the cluster billing runs in and the registry"
  type        = string
  default     = "../../../../ledger_service/infra/digitalocean/cloud/terraform.tfstate"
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

# Pods connect directly (PgBouncer on the database's own node slowed the ledger fourfold): every pod's
# instance_pool_size connections count against the plan's ~97 (4 GiB), during a rollout too: 3 pods
# (the HPA's max) + the one a rolling update adds, x 22, + the chron pod's 4 = 92. At 28 a rollout's new pod
# was refused ("remaining connection slots are reserved") until an old one stopped.
# A connection stays taken while the request delivers its at-least-once calls after the commit.
variable "instance_pool_size" {
  description = "Each billing pod's database connections"
  type        = number
  default     = 22
}

data "terraform_remote_state" "ledger" {
  backend = "local"
  config = {
    path = var.ledger_cloud_state
  }
}

data "digitalocean_kubernetes_cluster" "this" {
  name = data.terraform_remote_state.ledger.outputs.cluster_name
}

module "spec" {
  source      = "../../../../../service/infra/modules/spec"
  service_dir = abspath("${path.module}/../../..")
}

module "postgres" {
  source                = "../../../../../service/infra/modules/digitalocean/postgres"
  for_each              = toset(module.spec.owned_databases.postgres)
  name                  = each.key
  cluster_name          = "${data.digitalocean_kubernetes_cluster.this.name}-${replace(each.key, "_", "-")}"
  region                = data.digitalocean_kubernetes_cluster.this.region
  vpc_id                = data.digitalocean_kubernetes_cluster.this.vpc_uuid
  kubernetes_cluster_id = data.digitalocean_kubernetes_cluster.this.id
  size                  = var.database_size
  client_pool_size      = var.instance_pool_size
  connect_through_pool  = false
  engine_version        = var.database_version
}

output "cluster_name" {
  value = data.digitalocean_kubernetes_cluster.this.name
}

output "registry_name" {
  value = data.terraform_remote_state.ledger.outputs.registry_name
}

output "registry_endpoint" {
  value = data.terraform_remote_state.ledger.outputs.registry_endpoint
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
