# One `postgres:` resource of a service as a DigitalOcean managed PostgreSQL
# cluster: its database, the service's own user, a PgBouncer connection pool
# in front of it, and a firewall that only lets the Kubernetes cluster in.
#
# Two users, as boxpp's README asks: `<name>_owner` runs the migrations and owns
# the tables; `<name>`, the service, may read and write rows but not change the
# schema (../../kubernetes/migrations grants it that after every migration).
#
# The service connects through the pool (`settings`): every replica keeps its
# own pool_size connections to PgBouncer, which funnels them into pool_size
# server connections (var.pool_size), so adding replicas doesn't add load on
# PostgreSQL's connection slots. Migrations connect directly (`migrations_url`).
# The admin URL only lets the owner user create tables in `public`
# (PostgreSQL 15+ grants that to nobody but the database's owner).
#
# The database does not autoscale: `size` is chosen for the peak load and
# changed deliberately (a resize takes minutes and keeps the cluster online).
# Storage autoscaling is a switch in the control panel (Settings → Storage
# autoscaling); it grows the disk, never the CPU.

terraform {
  required_providers {
    digitalocean = { source = "digitalocean/digitalocean" }
  }
}

variable "name" {
  description = "The resource's name in the spec (e.g. ledger): the database, its user and its pool"
  type        = string
}

variable "cluster_name" {
  description = "The managed cluster's name, e.g. boxpp-staging-ledger"
  type        = string
}

variable "region" {
  type = string
}

variable "vpc_id" {
  description = "The VPC the cluster lives in (the Kubernetes cluster's)"
  type        = string
}

variable "kubernetes_cluster_id" {
  description = "The only cluster the firewall lets in"
  type        = string
}

variable "size" {
  description = "Node size slug. Standard Edition: at most 4 GiB of RAM (db-s-2vcpu-4gb) and no standby nodes on clusters created since 30 Nov 2026"
  type        = string
  default     = "db-s-2vcpu-4gb"
}

variable "node_count" {
  description = "1: a primary only; 2+: standby nodes for automatic failover (production)"
  type        = number
  default     = 1
}

variable "engine_version" {
  description = "PostgreSQL major version; the same as images.json's local image"
  type        = string
  default     = "18"
}

variable "pool_size" {
  description = "PgBouncer's server connections to PostgreSQL. About 4 per database vCPU: past that, more connections only add contention (the ledger's load test peaked at ~32 on 8 CPUs)"
  type        = number
  default     = 8
}

variable "pool_mode" {
  description = "transaction: a server connection per transaction (the service uses no session state: no prepared statements, SET or advisory locks)"
  type        = string
  default     = "transaction"
}

variable "connect_through_pool" {
  description = "The service connects through PgBouncer (true) or straight to PostgreSQL (false: every instance's pool_size connections count against the plan's limit)"
  type        = bool
  default     = true
}

variable "replica_name" {
  description = "The spec's name for the replica (a postgres resource with no db/<name>/ folder), e.g. ledger_replica"
  type        = string
  default     = null
}

variable "replica_pool_size" {
  description = "Each service instance's connections to the replica"
  type        = number
  default     = 2
}

variable "replica_size" {
  description = "A read-only replica for long read-only scans (a ledger's reconciliation), this size; null for none"
  type        = string
  default     = null
}

variable "client_pool_size" {
  description = "The settings' pool_size: connections each service instance keeps to PgBouncer"
  type        = number
  default     = 8
}

variable "autovacuum_naptime" {
  description = "Seconds between autovacuum's looks at each database (PostgreSQL's default: 60). A service with an outbox sets it lower: boxpp_outbox is a queue table, cleaned after a few hundred dead rows, and autovacuum only sees those thresholds this often. null keeps the default."
  type        = number
  default     = null
}

resource "digitalocean_database_cluster" "this" {
  name                 = var.cluster_name
  engine               = "pg"
  version              = var.engine_version
  size                 = var.size
  region               = var.region
  node_count           = var.node_count
  private_network_uuid = var.vpc_id


  maintenance_window {
    day  = "sunday"
    hour = "03:00:00"
  }
}

# The cluster's PostgreSQL settings, only when one is changed.
resource "digitalocean_database_postgresql_config" "this" {
  count              = var.autovacuum_naptime == null ? 0 : 1
  cluster_id         = digitalocean_database_cluster.this.id
  autovacuum_naptime = var.autovacuum_naptime
}

resource "digitalocean_database_db" "this" {
  cluster_id = digitalocean_database_cluster.this.id
  name       = var.name
}

resource "digitalocean_database_user" "this" {
  cluster_id = digitalocean_database_cluster.this.id
  name       = var.name

  # The API returns an empty settings block that Terraform then tries to remove, and
  # DigitalOcean refuses that update (user_settings required). Nothing here sets it.
  lifecycle {
    ignore_changes = [settings]
  }
}

resource "digitalocean_database_user" "owner" {
  cluster_id = digitalocean_database_cluster.this.id
  name       = "${var.name}_owner"

  lifecycle {
    ignore_changes = [settings]
  }
}

resource "digitalocean_database_connection_pool" "this" {
  count      = var.connect_through_pool ? 1 : 0
  cluster_id = digitalocean_database_cluster.this.id
  name       = var.name
  mode       = var.pool_mode
  size       = var.pool_size
  db_name    = digitalocean_database_db.this.name
  user       = digitalocean_database_user.this.name
}

resource "digitalocean_database_firewall" "this" {
  cluster_id = digitalocean_database_cluster.this.id

  rule {
    type  = "k8s"
    value = var.kubernetes_cluster_id
  }
}

# A read-only copy, kept up to date by PostgreSQL's replication (asynchronous: it lags the primary by
# milliseconds to seconds). The service reaches it directly, not through PgBouncer, with the same user.
resource "digitalocean_database_replica" "this" {
  count                = var.replica_size == null ? 0 : 1
  cluster_id           = digitalocean_database_cluster.this.id
  name                 = "${var.cluster_name}-replica"
  size                 = var.replica_size
  region               = var.region
  private_network_uuid = var.vpc_id
}

locals {
  user     = digitalocean_database_user.this.name
  password = digitalocean_database_user.this.password
  host     = digitalocean_database_cluster.this.private_host
  port     = digitalocean_database_cluster.this.port
}

output "settings" {
  description = "The service's settings entry for this database (DbSettings), through the pool, on the VPC's private network"
  sensitive   = true
  value = {
    host      = var.connect_through_pool ? one(digitalocean_database_connection_pool.this[*].private_host) : local.host
    port      = var.connect_through_pool ? one(digitalocean_database_connection_pool.this[*].port) : local.port
    user      = local.user
    password  = local.password
    database  = var.connect_through_pool ? one(digitalocean_database_connection_pool.this[*].name) : digitalocean_database_db.this.name # through PgBouncer, the database is the pool
    debug_on  = false
    pool_size = var.client_pool_size
  }
}

output "replica_settings" {
  description = "The read replica's settings entry (DbSettings), straight to it with the service's user; null without a replica"
  sensitive   = true
  value = var.replica_size == null ? null : {
    host      = one(digitalocean_database_replica.this[*].private_host)
    port      = one(digitalocean_database_replica.this[*].port)
    user      = local.user
    password  = local.password
    database  = digitalocean_database_db.this.name
    debug_on  = false
    pool_size = var.replica_pool_size
  }
}

output "migrations_url" {
  description = "dbmate URL: the owner user, straight to PostgreSQL (not through the pool)"
  sensitive   = true
  value       = "postgres://${digitalocean_database_user.owner.name}:${urlencode(digitalocean_database_user.owner.password)}@${local.host}:${local.port}/${digitalocean_database_db.this.name}?sslmode=require"
}

output "admin_url" {
  description = "The cluster's admin (doadmin) on this database, only to let the owner user create tables"
  sensitive   = true
  value       = "postgres://${digitalocean_database_cluster.this.user}:${urlencode(digitalocean_database_cluster.this.password)}@${local.host}:${local.port}/${digitalocean_database_db.this.name}?sslmode=require"
}

output "owner" {
  description = "The user that runs the migrations and owns the tables"
  value       = digitalocean_database_user.owner.name
}

output "database" {
  value = digitalocean_database_db.this.name
}

output "user" {
  description = "The service's user: rows only"
  value       = local.user
}

output "cluster_id" {
  value = digitalocean_database_cluster.this.id
}
