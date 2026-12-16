# A RabbitMQ broker for one service connection — one container per
# `resources.rabbitmq` name. Outputs the service's settings entry (RmqSettings).

terraform {
  required_providers {
    docker = { source = "kreuzwerker/docker" }
    random = { source = "hashicorp/random" }
  }
}

variable "loop_pause" {
  description = "RmqSettings.loop_pause, ms: the longest the client's loop sleeps when nothing happens (how soon it notices a silently lost channel or a due reconnect); publishes, confirms and deliveries wake it at once"
  type        = number
  default     = 100
}

variable "publish_timeout" {
  description = "RmqSettings.publish_timeout, ms: how long a publish waits for the broker's confirm"
  type        = number
  default     = 5000
}

variable "reconnect_first_backoff" {
  description = "RmqSettings.reconnect_first_backoff, ms: the wait before the first reconnect"
  type        = number
  default     = 1000
}

variable "reconnect_max_backoff" {
  description = "RmqSettings.reconnect_max_backoff, ms: the longest wait between reconnects"
  type        = number
  default     = 30000
}

variable "name" {
  description = "The resource name from the service spec (resources.rabbitmq), e.g. bus. Also the user name."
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

locals {
  image = coalesce(var.image, jsondecode(file("${path.module}/../../../images.json")).rabbitmq)
  host  = "${var.prefix}-rabbitmq-${var.name}"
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
  name     = local.host
  hostname = local.host # RabbitMQ keeps its data per node name
  image    = docker_image.this.image_id
  restart  = "unless-stopped"
  env = [
    "RABBITMQ_DEFAULT_USER=${var.name}",
    "RABBITMQ_DEFAULT_PASS=${random_password.password.result}",
  ]
  networks_advanced {
    name = var.network
  }
  ports {
    internal = 5672
  }
  ports {
    internal = 15672 # management UI
  }
  volumes {
    volume_name    = docker_volume.data.name
    container_path = "/var/lib/rabbitmq"
  }
  healthcheck {
    # the AMQP listener accepts connections (ping passes earlier). Each check starts an
    # Erlang VM (~0.7 CPU-seconds), so it runs every 3 s only while the broker starts (the
    # apply waits on it) and every 30 s after: every 3 s kept a core ~25% busy.
    test           = ["CMD", "rabbitmq-diagnostics", "-q", "check_port_connectivity"]
    interval       = "30s"
    start_period   = "120s"
    start_interval = "3s"
    timeout        = "10s"
    retries        = 3
  }
  wait         = true
  wait_timeout = 240
}

output "settings" {
  depends_on  = [docker_container.this] # usable once the container is healthy
  description = "The service's settings entry for this connection (RmqSettings)"
  sensitive   = true
  value = {
    host      = local.host
    port      = 5672
    vhost     = "/"
    username  = var.name
    password  = random_password.password.result
    tls       = false
    heartbeat = 60

    # The client's timings (RmqSettings): its loop's turn, how long a publish waits for the broker's
    # confirm, the reconnect backoff.
    loop_pause              = var.loop_pause
    publish_timeout         = var.publish_timeout
    reconnect_first_backoff = var.reconnect_first_backoff
    reconnect_max_backoff   = var.reconnect_max_backoff
  }
}

output "management_url" {
  value = "http://localhost:${[for p in docker_container.this.ports : p.external if p.internal == 15672][0]}"
}
