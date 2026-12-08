# A boxpp service: its image, run on the environment's network with the
# settings Terraform rendered from its resources (the entry names are the ones
# the spec's `resources:` declares). The settings are written into the
# container, never to disk. With a health_check the apply waits until the
# service is healthy, and fails if it does not start — `docker logs <name>` tells why.

terraform {
  required_providers {
    docker = { source = "kreuzwerker/docker" }
  }
}

variable "name" {
  description = "Container name"
  type        = string
}

variable "image" {
  description = "The service image (built with its Dockerfile)"
  type        = string
}

variable "command" {
  description = "The service's command line; the settings file is at /app/config/settings.json"
  type        = list(string)
}

variable "network" {
  type = string
}

variable "settings" {
  description = "The service's settings (generated Settings model): base + one list per resource kind"
  type        = any
  sensitive   = true
}

variable "ports" {
  description = "Ports published 1:1 on this machine (HTTP servers, WebSocket servers)"
  type        = list(number)
  default     = []
}

variable "health_check" {
  description = "Docker healthcheck test the apply waits on, e.g. [\"CMD\", \"curl\", \"-fs\", \"http://localhost:9080/health\"]; null: no healthcheck, no wait"
  type        = list(string)
  default     = null
}

variable "after" {
  description = "Values to wait for, e.g. the migrations modules' `applied`"
  type        = list(string)
  default     = []
}

data "docker_image" "this" {
  name = var.image
}

resource "terraform_data" "after" {
  input = var.after
}

resource "docker_container" "this" {
  name    = var.name
  image   = data.docker_image.this.id # a rebuilt image replaces the container
  restart = "unless-stopped"
  command = var.command
  networks_advanced {
    name = var.network
  }
  dynamic "ports" {
    # in Docker's order (ascending), or every plan would show a change
    for_each = [for p in sort([for p in var.ports : format("%05d", p)]) : tonumber(p)]
    content {
      internal = ports.value
      external = ports.value
    }
  }
  upload {
    file    = "/app/config/settings.json"
    content = jsonencode(var.settings)
  }
  dynamic "healthcheck" {
    for_each = var.health_check == null ? [] : [var.health_check]
    content {
      test         = healthcheck.value
      interval     = "2s"
      timeout      = "5s"
      retries      = 30
      start_period = "15s" # set explicitly: Docker would take it from the image
    }
  }
  wait         = var.health_check != null
  wait_timeout = 90
  lifecycle {
    replace_triggered_by = [terraform_data.after]
  }
}
