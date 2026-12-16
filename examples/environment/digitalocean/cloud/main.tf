# The environment the example services run in on DigitalOcean, stack 1 of 2: what they share.
#
#   a DOKS cluster in the region's default VPC, whose node pool autoscales (min_nodes..max_nodes)
#   the account's container registry (one per account)
#
# Every service then adds its own stacks (examples/<service>/infra/digitalocean/{cloud,k8s}): its
# databases, named after this environment, and what it runs in the cluster. No service creates or
# names what the others share. Stack 2 (../k8s) installs what the cluster itself needs.
# README.md in the folder above has the names and the order.
#
#   export DIGITALOCEAN_TOKEN=...        # a DigitalOcean API token (read + write)
#   tools/boxpp-terraform -chdir=examples/environment/digitalocean/cloud init
#   tools/boxpp-terraform -chdir=examples/environment/digitalocean/cloud apply

terraform {
  required_version = ">= 1.10"
  required_providers {
    digitalocean = {
      source  = "digitalocean/digitalocean"
      version = "~> 2.40"
    }
  }

  # The state is in the Spaces bucket boxpp-terraform (never in git: it holds secrets), locked while a
  # run holds it. Another environment: init -backend-config="key=<environment>/environment/cloud.tfstate".
  backend "s3" {
    bucket                      = "boxpp-terraform"
    key                         = "boxpp-staging/environment/cloud.tfstate"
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
  description = "The environment's name, boxpp-<stage>: the cluster is named so, every service's database starts with it, and the stacks keep their state under it in the bucket"
  type        = string
  default     = "boxpp-staging"
}

variable "region" {
  type    = string
  default = "fra1"
}

variable "registry_name" {
  description = "The account's container registry (one per account, a globally unique name): images are registry.digitalocean.com/<name>/<service>-service"
  type        = string
  default     = "boxpp"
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

# Nodes count against the account's Droplet limit (doctl account get): 3 on this account.
variable "max_nodes" {
  type    = number
  default = 3
}

variable "ha_control_plane" {
  type    = bool
  default = false
}

module "cluster" {
  source           = "../../../../service/infra/modules/digitalocean/kubernetes-cluster"
  name             = var.environment
  region           = var.region
  node_size        = var.node_size
  min_nodes        = var.min_nodes
  max_nodes        = var.max_nodes
  ha_control_plane = var.ha_control_plane
  create_registry  = true
  registry_name    = var.registry_name
}

output "name" {
  description = "The environment's name: a service's database is <name>-<resource>"
  value       = var.environment
}

output "region" {
  value = module.cluster.region
}

output "cluster_name" {
  value = module.cluster.cluster_name
}

output "cluster_id" {
  value = module.cluster.cluster_id
}

output "vpc_id" {
  value = module.cluster.vpc_id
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
