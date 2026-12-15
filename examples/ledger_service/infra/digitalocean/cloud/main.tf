# ledger_service on DigitalOcean, stack 1 of 2: what lives outside Kubernetes.
#
#   a VPC and a DOKS cluster whose node pool autoscales (min_nodes..max_nodes)
#   the account's container registry (create_registry)
#   a managed PostgreSQL per spec postgres resource (`ledger`), with a PgBouncer
#   pool and a firewall that only lets the cluster in
#
# Stack 2 (../k8s) runs the service inside the cluster from this stack's outputs.
# Two stacks because Terraform's Kubernetes provider needs a cluster that
# already exists. README.md in the folder above walks through it.
#
#   export DIGITALOCEAN_TOKEN=...        # a DigitalOcean API token (read + write)
#   cp terraform.tfvars.example terraform.tfvars   # then edit registry_name
#   tools/boxpp-terraform -chdir=examples/ledger_service/infra/digitalocean/cloud init
#   tools/boxpp-terraform -chdir=examples/ledger_service/infra/digitalocean/cloud apply

terraform {
  required_version = ">= 1.6"
  required_providers {
    digitalocean = {
      source  = "digitalocean/digitalocean"
      version = "~> 2.40"
    }
  }

  # The state holds the database passwords: never commit it. Before production,
  # keep it in a DigitalOcean Spaces bucket (an S3 backend) instead of this folder.
}

provider "digitalocean" {} # DIGITALOCEAN_TOKEN

variable "name" {
  description = "The environment's name: the cluster, VPC and database names start with it"
  type        = string
  default     = "ledger-staging"
}

variable "region" {
  type    = string
  default = "fra1"
}

variable "registry_name" {
  description = "The account's container registry (globally unique name)"
  type        = string
}

variable "create_registry" {
  description = "false when the account's registry already exists"
  type        = bool
  default     = true
}

variable "node_size" {
  description = "2 vCPU / 4 GiB shared-CPU droplets: two ledger pods (500m each) per node next to the system pods"
  type        = string
  default     = "s-2vcpu-4gb"
}

variable "min_nodes" {
  type    = number
  default = 2
}

variable "max_nodes" {
  type    = number
  default = 4
}

variable "ha_control_plane" {
  type    = bool
  default = false
}

variable "database_size" {
  description = "The largest Standard Edition plan; production wants more CPU and a standby node (Advanced Edition)"
  type        = string
  default     = "db-s-2vcpu-4gb"
}

variable "database_nodes" {
  type    = number
  default = 1
}

# A posting is a dozen statements in a row, each a network round trip to the managed
# database (~17 ms per posting unloaded), so throughput is connections / latency, not
# database CPU: with 8 connections staging posted 162 deposits/s at 10% database CPU
# (2026-12-14). With the hot rows sharded the database's sessions sat "idle in transaction" waiting
# for the next round trip, so more postings in flight cost it little. A 4 GiB plan allows ~97
# connections; 75 leaves room for the admin and migrations.
variable "database_pool_size" {
  description = "PgBouncer's connections to PostgreSQL (the postings in flight at once)"
  type        = number
  default     = 75
}

# DigitalOcean's PgBouncer runs on the database's own node: through it, staging's postings took
# four times as long (median 1.2 s against 308 ms at the same load, 2026-12-14). Direct, every pod's
# connections count against the plan's ~97: 6 API pods x 14 + the chron pod's 4 + the migrations.
variable "connect_through_pool" {
  description = "Pods reach PostgreSQL through PgBouncer (true) or directly (false: pods x instance_pool_size must stay under the plan's ~97 connections)"
  type        = bool
  default     = false
}

# The spec's postgres resources with no db/<name>/ folder are read replicas here: each names the
# database it copies. ledger_replica is what reconciliation reads (its long scans leave the primary
# alone). The cheapest size that holds the primary's 60 GiB disk.
variable "database_replicas" {
  description = "A postgres resource the service doesn't own, by name: the owned resource it is a read replica of"
  type        = map(string)
  default     = { ledger_replica = "ledger" }
}

variable "database_version" {
  description = "PostgreSQL major version (boxpp's default and local image too). 18, not 16: 18 keeps up to max_locks_per_transaction (64) relation locks per connection in its fast path, 16 only 16, and a posting locks 36 (5 tables, their indexes, the catalogs its foreign keys reference), so on 16 the shared lock manager's LWLocks (LockManager waits) slowed every statement as concurrency grew"
  type        = string
  default     = "18"
}

variable "database_replica_size" {
  type    = string
  default = "db-s-1vcpu-2gb"
}

variable "instance_pool_size" {
  description = "Each ledger pod's database connections. On the 2-vCPU database, with connections recycled across pods (keep_alive_requests), 8 per pod served rate 100 with p99 1.4 s against 2.1–2.3 s for 4 (requests queued for a connection) and 3.1 s for 14 (statements queued for the database's CPU). A pod's HTTP threads wait for one"
  type        = number
  default     = 8
}

module "spec" {
  source      = "../../../../../service/infra/modules/spec"
  service_dir = abspath("${path.module}/../../..")
}

module "cluster" {
  source           = "../../../../../service/infra/modules/digitalocean/kubernetes-cluster"
  name             = var.name
  region           = var.region
  node_size        = var.node_size
  min_nodes        = var.min_nodes
  max_nodes        = var.max_nodes
  ha_control_plane = var.ha_control_plane
  create_registry  = var.create_registry
  registry_name    = var.registry_name
}

module "postgres" {
  source                = "../../../../../service/infra/modules/digitalocean/postgres"
  for_each              = toset(module.spec.owned_databases.postgres)
  name                  = each.key
  cluster_name          = "${var.name}-${replace(each.key, "_", "-")}"
  region                = var.region
  vpc_id                = module.cluster.vpc_id
  kubernetes_cluster_id = module.cluster.cluster_id
  size                  = var.database_size
  node_count            = var.database_nodes
  pool_size             = var.database_pool_size
  client_pool_size      = var.instance_pool_size
  replica_name          = one([for replica, primary in var.database_replicas : replica if primary == each.key])
  replica_size          = contains(values(var.database_replicas), each.key) ? var.database_replica_size : null
  connect_through_pool  = var.connect_through_pool
  engine_version        = var.database_version
}

output "cluster_name" {
  value = module.cluster.cluster_name
}

output "registry_name" {
  value = module.cluster.registry_name
}

output "registry_endpoint" {
  value = module.cluster.registry_endpoint
}

output "kubeconfig" {
  description = "Point kubectl at the cluster"
  value       = "doctl kubernetes cluster kubeconfig save ${module.cluster.cluster_name}"
}

output "postgres" {
  description = "Each database's connection, for ../k8s"
  sensitive   = true
  value = merge(
    { for n, m in module.postgres : n => {
      settings       = m.settings
      migrations_url = m.migrations_url
      admin_url      = m.admin_url
      database       = m.database
      owner          = m.owner
      user           = m.user
    } },
    { for replica, primary in var.database_replicas : replica => { settings = module.postgres[primary].replica_settings } },
  )
}
