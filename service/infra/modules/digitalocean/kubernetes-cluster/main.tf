# A DigitalOcean Kubernetes (DOKS) cluster in its region's default VPC, with one node pool
# that the cluster autoscaler grows when pods don't fit and shrinks when nodes
# sit idle, and (optionally) the account's container registry.
#
# The control plane is free; the nodes are billed as droplets. A DigitalOcean
# account has one registry, so only one stack creates it (create_registry).

terraform {
  required_providers {
    digitalocean = { source = "digitalocean/digitalocean" }
  }
}

variable "name" {
  description = "Cluster name, also its node pool's prefix, e.g. boxpp-staging"
  type        = string
}

variable "region" {
  description = "DigitalOcean region slug"
  type        = string
  default     = "fra1"
}

variable "kubernetes_version_prefix" {
  description = "Newest DOKS version starting with this, e.g. \"1.33.\"; \"\" for the newest"
  type        = string
  default     = ""
}

variable "node_size" {
  description = "Droplet size of each node"
  type        = string
  default     = "s-2vcpu-4gb"
}

variable "min_nodes" {
  description = "The node pool never shrinks below this (2: a node can fail or drain without an outage)"
  type        = number
  default     = 2
}

variable "max_nodes" {
  description = "The node pool never grows beyond this: the cost ceiling"
  type        = number
  default     = 4
}

variable "ha_control_plane" {
  description = "A highly available control plane (billed monthly); worth it for production"
  type        = bool
  default     = false
}

variable "create_registry" {
  description = "Create the account's container registry (one per account) here"
  type        = bool
  default     = true
}

variable "registry_name" {
  description = "The account's container registry name (globally unique): images are registry.digitalocean.com/<name>/<image>"
  type        = string
}

variable "registry_tier" {
  description = "Registry plan: starter (1 repository, 500 MiB), basic (5 repositories, 5 GiB) or professional"
  type        = string
  default     = "basic"
}

data "digitalocean_kubernetes_versions" "this" {
  version_prefix = var.kubernetes_version_prefix
}

resource "digitalocean_container_registry" "this" {
  count                  = var.create_registry ? 1 : 0
  name                   = var.registry_name
  subscription_tier_slug = var.registry_tier
  region                 = var.region
}

resource "digitalocean_kubernetes_cluster" "this" {
  name    = var.name
  region  = var.region
  version = data.digitalocean_kubernetes_versions.this.latest_version
  # No vpc_uuid: the cluster goes in the region's default VPC, which DigitalOcean keeps (it refuses to
  # delete a default VPC), so the environment owns no VPC and nothing outlives a destroy.
  ha = var.ha_control_plane

  # Patch releases arrive in the maintenance window; surge upgrades add a node
  # before draining one, so the pods move without losing capacity.
  auto_upgrade  = true
  surge_upgrade = true

  maintenance_policy {
    day        = "sunday"
    start_time = "04:00"
  }

  node_pool {
    name       = "${var.name}-pool"
    size       = var.node_size
    auto_scale = true
    min_nodes  = var.min_nodes
    max_nodes  = var.max_nodes
  }

  lifecycle {
    # auto_upgrade moves the version; a minor upgrade is a deliberate change
    # (the console or doctl), not a side effect of the next apply.
    ignore_changes = [version]
  }
}

output "cluster_name" {
  value = digitalocean_kubernetes_cluster.this.name
}

output "cluster_id" {
  value = digitalocean_kubernetes_cluster.this.id
}

output "vpc_id" {
  description = "The region's default VPC, which the cluster is in: a service's database goes there too"
  value       = digitalocean_kubernetes_cluster.this.vpc_uuid
}

output "region" {
  value = var.region
}

output "registry_name" {
  value = var.registry_name
}

output "registry_endpoint" {
  description = "Prefix of the images, e.g. registry.digitalocean.com/<name>"
  value       = "registry.digitalocean.com/${var.registry_name}"
}
