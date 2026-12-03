# demo_service — its whole local environment.
#
# Everything comes from the spec's `resources:` block
# (protocol/spec/service/DemoService.yaml): one container per database, Redis
# and broker it declares, each database's migrations (db/<name>/migrations),
# the settings rendered from those resources, and the service itself. Declare
# another resource in the spec and the next apply creates it.
#
#   docker build -f examples/demo_service/docker/Dockerfile.builder -t demo-service --progress=plain .
#   export TF_VAR_tgbot_tokens='{main="<the main bot's token>"}'
#   tools/boxpp-terraform -chdir=examples/demo_service/infra/local init
#   tools/boxpp-terraform -chdir=examples/demo_service/infra/local apply

terraform {
  required_version = ">= 1.6"
  required_providers {
    docker = {
      source  = "kreuzwerker/docker"
      version = "~> 3.0"
    }
    random = {
      source  = "hashicorp/random"
      version = "~> 3.6"
    }
  }
}

provider "docker" {}

variable "tgbot_tokens" {
  description = "Token of each declared Telegram bot, by name: TF_VAR_tgbot_tokens='{main=\"…\"}'"
  type        = map(string)
  default     = {}
  sensitive   = true
}

module "local" {
  source      = "../../../../service/infra/modules/docker/local-environment"
  service_dir = abspath("${path.module}/../..")

  # Fixed dev keys, so the README's curl examples work; anything left out gets a random one.
  http_api_keys = {
    public = "public-api-key-change-in-production"
    admin  = "secret-api-key-change-in-production"
  }
  tgbot_tokens = var.tgbot_tokens
  health_check = ["CMD", "curl", "-fs", "http://localhost:9080/public/health"]
}

output "resources" {
  value = module.local.resources
}

output "endpoints" {
  value = module.local.endpoints
}

output "database_ports" {
  value = module.local.database_ports
}

output "rabbitmq_management" {
  value = module.local.rabbitmq_management
}

output "migrations" {
  value = module.local.migrations
}

output "settings" {
  value     = module.local.settings
  sensitive = true
}
