# A MySQL database owned by one service — one container per `resources.mysql`
# name, on the environment's Docker network. Outputs the service's settings
# entry (DbSettings) and the URL its migrations are applied with.

terraform {
  required_providers {
    docker = { source = "kreuzwerker/docker" }
    random = { source = "hashicorp/random" }
  }
}

variable "name" {
  description = "The resource name from the service spec (resources.mysql), e.g. audit. Also the database and user name."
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
  image = coalesce(var.image, jsondecode(file("${path.module}/../../../images.json")).mysql)
  host  = "${var.prefix}-mysql-${var.name}"
}

resource "random_password" "root" {
  length  = 24
  special = false
}

resource "random_password" "password" {
  length  = 24
  special = false
}

resource "docker_image" "this" {
  name         = local.image
  keep_locally = true
}

resource "docker_volume" "data" {
  name = "${local.host}-data"
}

resource "docker_container" "this" {
  name    = local.host
  image   = docker_image.this.image_id
  restart = "unless-stopped"
  env = [
    "MYSQL_ROOT_PASSWORD=${random_password.root.result}",
    "MYSQL_DATABASE=${var.name}",
    "MYSQL_USER=${var.name}",
    "MYSQL_PASSWORD=${random_password.password.result}",
  ]
  networks_advanced {
    name = var.network
  }
  ports {
    internal = 3306 # a free host port, for database tools (see the outputs)
  }
  volumes {
    volume_name    = docker_volume.data.name
    container_path = "/var/lib/mysql"
  }
  healthcheck {
    # over TCP: the image's init phase does not listen on it
    test     = ["CMD-SHELL", "mysqladmin ping -h 127.0.0.1 -u ${var.name} -p$MYSQL_PASSWORD --silent"]
    interval = "2s"
    timeout  = "5s"
    retries  = 90
  }
  wait         = true
  wait_timeout = 240
}

output "settings" {
  depends_on  = [docker_container.this] # usable once the container is healthy
  description = "The service's settings entry for this database (DbSettings)"
  sensitive   = true
  value = {
    name      = var.name
    host      = local.host
    port      = 3306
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
  value       = "mysql://${var.name}:${random_password.password.result}@${local.host}:3306/${var.name}"
}

output "host_port" {
  description = "The database's port on this machine, for database tools"
  value       = docker_container.this.ports[0].external
}
