# A PostgreSQL database owned by one service — one container per
# `resources.postgres` name, on the environment's Docker network.
# Outputs the service's settings entry (DbSettings) and the URL its
# migrations are applied with.

terraform {
  required_providers {
    docker = { source = "kreuzwerker/docker" }
    random = { source = "hashicorp/random" }
  }
}

variable "name" {
  description = "The resource name from the service spec (resources.postgres), e.g. notes. Also the database and user name."
  type        = string
}

variable "prefix" {
  description = "Container name prefix, e.g. the service name"
  type        = string
}

variable "network" {
  description = "Docker network the service and its resources share"
  type        = string
}

variable "image" {
  description = "Image; defaults to the one pinned in boxpp's service/infra/images.json"
  type        = string
  default     = null
}

variable "pool_size" {
  type    = number
  default = 10
}

locals {
  image = coalesce(var.image, jsondecode(file("${path.module}/../../../images.json")).postgres)
  host  = "${var.prefix}-postgres-${var.name}"
}

resource "random_password" "password" {
  length  = 24
  special = false
}

resource "docker_image" "this" {
  name         = local.image
  keep_locally = true
}

# PostgreSQL 18's image keeps a cluster under /var/lib/postgresql/<major>/docker, so the volume is
# that whole folder: a later major starts its own cluster beside the old one, which pg_upgrade can
# read. (Up to 16 the volume was `<host>-data` at /var/lib/postgresql/data; it is left behind.)
resource "docker_volume" "data" {
  name = "${local.host}-postgresql"
}

resource "docker_container" "this" {
  name    = local.host
  image   = docker_image.this.image_id
  restart = "unless-stopped"
  env = [
    "POSTGRES_DB=${var.name}",
    "POSTGRES_USER=${var.name}",
    "POSTGRES_PASSWORD=${random_password.password.result}",
  ]
  networks_advanced {
    name = var.network
  }
  ports {
    internal = 5432 # a free host port, for database tools (see the outputs)
  }
  volumes {
    volume_name    = docker_volume.data.name
    container_path = "/var/lib/postgresql"
  }
  healthcheck {
    # over TCP: the image's init phase serves only the unix socket
    test     = ["CMD", "pg_isready", "-h", "127.0.0.1", "-U", var.name, "-d", var.name]
    interval = "2s"
    timeout  = "5s"
    retries  = 60
  }
  wait         = true
  wait_timeout = 180
}

output "settings" {
  depends_on  = [docker_container.this] # usable once the container is healthy
  description = "The service's settings entry for this database (DbSettings)"
  sensitive   = true
  value = {
    name      = var.name
    host      = local.host
    port      = 5432
    user      = var.name
    password  = random_password.password.result
    database  = var.name
    debug_on  = false
    pool_size = var.pool_size
  }
}

output "migrations_url" {
  depends_on  = [docker_container.this] # usable once the container is healthy
  description = "dbmate URL, reachable on the environment's network"
  sensitive   = true
  value       = "postgres://${var.name}:${random_password.password.result}@${local.host}:5432/${var.name}?sslmode=disable"
}

output "host_port" {
  description = "The database's port on this machine, for database tools"
  value       = docker_container.this.ports[0].external
}
