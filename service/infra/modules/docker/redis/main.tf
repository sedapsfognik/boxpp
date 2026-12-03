# A Redis instance used by one service — one container per `resources.redis`
# name. Outputs the service's settings entry (RedisSettings).

terraform {
  required_providers {
    docker = { source = "kreuzwerker/docker" }
  }
}

variable "name" {
  description = "The resource name from the service spec (resources.redis), e.g. cache"
  type        = string
}

variable "prefix" {
  type = string
}

variable "network" {
  type = string
}

variable "image" {
  type    = string
  default = null
}

variable "pool_size" {
  type    = number
  default = 5
}

locals {
  image = coalesce(var.image, jsondecode(file("${path.module}/../../../images.json")).redis)
  host  = "${var.prefix}-redis-${var.name}"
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
  command = ["redis-server", "--save", "60", "1", "--loglevel", "warning"]
  networks_advanced {
    name = var.network
  }
  ports {
    internal = 6379
  }
  volumes {
    volume_name    = docker_volume.data.name
    container_path = "/data"
  }
  healthcheck {
    test     = ["CMD", "redis-cli", "ping"]
    interval = "2s"
    timeout  = "5s"
    retries  = 30
  }
  wait         = true
  wait_timeout = 60
}

output "settings" {
  depends_on  = [docker_container.this] # usable once the container is healthy
  description = "The service's settings entry for this Redis (RedisSettings)"
  value = {
    name      = var.name
    host      = local.host
    port      = 6379
    password  = ""
    db        = 0
    pool_size = var.pool_size
  }
}

output "host_port" {
  value = docker_container.this.ports[0].external
}
