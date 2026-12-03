# demo_service — the whole local environment: every resource the spec declares
# (protocol/spec/service/DemoService.yaml, `resources:`), the databases'
# migrations, and the service itself, on one Docker network.
#
#   docker build -f examples/demo_service/docker/Dockerfile.builder -t demo-service --progress=plain .
#   tools/boxpp-terraform -chdir=examples/demo_service/infra/local init
#   tools/boxpp-terraform -chdir=examples/demo_service/infra/local apply
#
# Each resource name maps 1:1: `postgres: [notes]` → module "notes" → the
# `notes` settings entry → db/notes/migrations → db::notes::… → notesPostgres().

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

locals {
  prefix = "demo"
  db_dir = abspath("${path.module}/../../db")
}

resource "docker_network" "this" {
  name = "${local.prefix}-local"
}

# --- resources.postgres / resources.mysql: the service's own databases -------

module "notes" {
  source  = "../../../../service/infra/modules/docker/postgres"
  name    = "notes"
  prefix  = local.prefix
  network = docker_network.this.name
}

module "audit" {
  source  = "../../../../service/infra/modules/docker/mysql"
  name    = "audit"
  prefix  = local.prefix
  network = docker_network.this.name
}

module "notes_migrations" {
  source         = "../../../../service/infra/modules/docker/migrations"
  name           = "notes"
  prefix         = local.prefix
  network        = docker_network.this.name
  url            = module.notes.migrations_url
  migrations_dir = "${local.db_dir}/notes/migrations"
}

module "audit_migrations" {
  source         = "../../../../service/infra/modules/docker/migrations"
  name           = "audit"
  prefix         = local.prefix
  network        = docker_network.this.name
  url            = module.audit.migrations_url
  migrations_dir = "${local.db_dir}/audit/migrations"
}

# --- resources.redis / resources.rabbitmq -------------------------------------

module "cache" {
  source  = "../../../../service/infra/modules/docker/redis"
  name    = "cache"
  prefix  = local.prefix
  network = docker_network.this.name
}

module "bus" {
  source  = "../../../../service/infra/modules/docker/rabbitmq"
  name    = "bus"
  prefix  = local.prefix
  network = docker_network.this.name
}

# --- the service --------------------------------------------------------------

locals {
  http_logging = {
    log_request = true
    log_200     = true
    log_400     = true
    log_401     = true
    log_404     = true
    log_500     = true
  }

  settings = merge(
    {
      base = {
        service_name       = "demo_service"
        crash_dumps_folder = "/app/crashes"
        logs_folder        = "/app/logs"
      }
      # resources.http and resources.websocket are the service's own servers
      http = [
        merge(local.http_logging, {
          name          = "public"
          service_port  = var.ports.http_public
          threads_count = 4
          jwt_hs512key  = random_password.jwt.result
          jwt_ttl       = 3600
          api_key       = var.public_api_key
        }),
        merge(local.http_logging, {
          name          = "admin"
          service_port  = var.ports.http_admin
          threads_count = 4
          jwt_hs512key  = random_password.jwt.result
          jwt_ttl       = 3600
          api_key       = var.admin_api_key
        }),
      ]
      websocket = [{
        name          = "public"
        host          = "0.0.0.0"
        port          = var.ports.websocket
        tls           = false
        threads_count = 4
      }]
      postgres = [module.notes.settings]
      mysql    = [module.audit.settings]
      redis    = [module.cache.settings]
      rabbitmq = [module.bus.settings]
    },
    # resources.tgbot: Telegram needs a real bot token. Without one the entry is
    # left out, and the service refuses to start, saying the `main` bot is missing.
    var.telegram_bot_token == "" ? {} : {
      tgbot = [{
        name            = "main"
        token           = var.telegram_bot_token
        polling_timeout = 30
        log_commands    = true
        log_messages    = true
      }]
    }
  )
}

resource "random_password" "jwt" {
  length  = 48
  special = false
}

module "service" {
  source     = "../../../../service/infra/modules/docker/service"
  name       = "${local.prefix}-service"
  image      = var.service_image
  command    = ["/app/demo_service", "/app/config/settings.json"]
  network    = docker_network.this.name
  settings   = local.settings
  ports      = [var.ports.http_public, var.ports.http_admin, var.ports.websocket]
  health_url = "http://localhost:${var.ports.http_public}/public/health"
  after      = [module.notes_migrations.applied, module.audit_migrations.applied]
}
