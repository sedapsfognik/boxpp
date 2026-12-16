# The environment the example services run in on DigitalOcean, stack 2 of 2: what the cluster
# itself needs, whichever services run in it.
#
#   metrics-server (every service's HorizontalPodAutoscaler reads pod CPU from it)
#
# It reads ../cloud's outputs (its state in the bucket) and the cluster's credentials from
# DigitalOcean on every run.
#
#   export DIGITALOCEAN_TOKEN=...
#   tools/boxpp-terraform -chdir=examples/environment/digitalocean/k8s init
#   tools/boxpp-terraform -chdir=examples/environment/digitalocean/k8s apply

terraform {
  required_version = ">= 1.10"
  required_providers {
    digitalocean = {
      source  = "digitalocean/digitalocean"
      version = "~> 2.40"
    }
    helm = {
      source  = "hashicorp/helm"
      version = "~> 3.0"
    }
  }

  # The state is in the Spaces bucket boxpp-terraform (never in git: it holds secrets), locked while a
  # run holds it. Another environment: init -backend-config="key=<environment>/environment/k8s.tfstate".
  backend "s3" {
    bucket                      = "boxpp-terraform"
    key                         = "boxpp-staging/environment/k8s.tfstate"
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

variable "environment" {
  description = "The environment this runs in (examples/environment/digitalocean): where the other stacks' state is"
  type        = string
  default     = "boxpp-staging"
}

module "cloud_state" {
  source = "../../../../service/infra/modules/digitalocean/stack-state"
  key    = "${var.environment}/environment/cloud.tfstate"
}

provider "digitalocean" {} # DIGITALOCEAN_TOKEN

# The cluster's credentials, fresh on every run (DOKS tokens expire).
data "digitalocean_kubernetes_cluster" "this" {
  name = module.cloud_state.outputs.cluster_name
}

provider "helm" {
  kubernetes = {
    host                   = data.digitalocean_kubernetes_cluster.this.endpoint
    token                  = data.digitalocean_kubernetes_cluster.this.kube_config[0].token
    cluster_ca_certificate = base64decode(data.digitalocean_kubernetes_cluster.this.kube_config[0].cluster_ca_certificate)
  }
}

module "metrics_server" {
  source = "../../../../service/infra/modules/kubernetes/metrics-server"
}
