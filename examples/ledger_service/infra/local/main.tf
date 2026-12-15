# ledger_service — its whole local environment.
#
# Everything comes from the spec's `resources:` block
# (protocol/spec/service/LedgerService.yaml): a PostgreSQL container `ledger`
# with db/ledger/migrations applied by dbmate, a RabbitMQ `payments`, the
# settings rendered from them, and the service itself. It runs next to the
# demo's environment: its own network and containers, HTTP on 9180/9181.
#
#   docker build -f examples/ledger_service/docker/Dockerfile.builder -t ledger-service --progress=plain .
#   tools/boxpp-terraform -chdir=examples/ledger_service/infra/local init
#   tools/boxpp-terraform -chdir=examples/ledger_service/infra/local apply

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

module "local" {
  source      = "../../../../service/infra/modules/docker/local-environment"
  service_dir = abspath("${path.module}/../..")

  http_ports = {
    public = 9180
    admin  = 9181
  }
  # The spec's ledger_replica (no db/ folder) is, locally, the ledger database itself.
  database_aliases = { ledger_replica = "ledger" }

  # Fixed dev keys, so the README's curl examples and scripts/story.sh work.
  http_api_keys = {
    public = "public-api-key-change-in-production"
    admin  = "secret-api-key-change-in-production"
  }
  health_check = ["CMD", "curl", "-fs", "http://localhost:9180/health"]

  # The ledger's own settings fields (LedgerSettings): the example settings, one place for every
  # environment; the module replaces its `base` and resource keys with the environment's.
  service_settings = jsondecode(file("${path.module}/../../config/settings.example.json"))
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
