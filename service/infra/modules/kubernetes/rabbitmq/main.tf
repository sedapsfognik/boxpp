# One `rabbitmq:` resource of a service, inside the cluster: a single-node
# RabbitMQ (StatefulSet) with its data on a DigitalOcean block-storage volume,
# so queued messages survive a restart, and a Service for the service's pods.
# DigitalOcean has no managed RabbitMQ.
#
# One node, not a cluster: a node failure delays messages (the pod comes back on
# another node with the same volume) but loses none that were persisted. Three
# nodes with quorum queues are the next step when that delay matters.

terraform {
  required_providers {
    kubernetes = { source = "hashicorp/kubernetes" }
    random     = { source = "hashicorp/random" }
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
  description = "The resource's name in the spec, e.g. payments"
  type        = string
}

variable "prefix" {
  description = "Object name prefix, e.g. ledger-service"
  type        = string
}

variable "namespace" {
  type = string
}

variable "image" {
  type    = string
  default = null
}

variable "storage" {
  description = "Size of the data volume"
  type        = string
  default     = "10Gi"
}

locals {
  image = coalesce(var.image, jsondecode(file("${path.module}/../../../images.json")).rabbitmq)
  full  = "${var.prefix}-rabbitmq-${var.name}"
  host  = "${local.full}.${var.namespace}.svc.cluster.local"
}

resource "random_password" "password" {
  length  = 32
  special = false
}

resource "kubernetes_secret_v1" "this" {
  metadata {
    name      = local.full
    namespace = var.namespace
  }
  data = {
    username = var.name
    password = random_password.password.result
  }
}

resource "kubernetes_service_v1" "this" {
  metadata {
    name      = local.full
    namespace = var.namespace
  }
  spec {
    selector = { app = local.full }
    port {
      name = "amqp"
      port = 5672
    }
    port {
      name = "management"
      port = 15672
    }
  }
}

resource "kubernetes_stateful_set_v1" "this" {
  metadata {
    name      = local.full
    namespace = var.namespace
  }

  spec {
    service_name = local.full
    replicas     = 1

    selector {
      match_labels = { app = local.full }
    }

    template {
      metadata {
        labels = { app = local.full }
      }

      spec {
        container {
          name  = "rabbitmq"
          image = local.image

          env {
            name = "RABBITMQ_DEFAULT_USER"
            value_from {
              secret_key_ref {
                name = kubernetes_secret_v1.this.metadata[0].name
                key  = "username"
              }
            }
          }
          env {
            name = "RABBITMQ_DEFAULT_PASS"
            value_from {
              secret_key_ref {
                name = kubernetes_secret_v1.this.metadata[0].name
                key  = "password"
              }
            }
          }
          # Erlang's schedulers spin while idle; in a container that is CPU the
          # node pays for (the local container idles at 45–140%).
          env {
            name  = "RABBITMQ_SERVER_ADDITIONAL_ERL_ARGS"
            value = "+sbwt none +sbwtdcpu none +sbwtdio none"
          }

          port {
            name           = "amqp"
            container_port = 5672
          }
          port {
            name           = "management"
            container_port = 15672
          }

          resources {
            requests = {
              cpu    = "250m"
              memory = "512Mi"
            }
            limits = {
              memory = "1Gi"
            }
          }

          readiness_probe {
            exec {
              command = ["rabbitmq-diagnostics", "-q", "check_port_connectivity"]
            }
            initial_delay_seconds = 10
            period_seconds        = 15
            timeout_seconds       = 10
          }
          # `ping` (the node is up and answers), not `status`, which gathers the whole
          # node's state and can take seconds on a busy broker: RabbitMQ's own advice.
          liveness_probe {
            exec {
              command = ["rabbitmq-diagnostics", "-q", "ping"]
            }
            initial_delay_seconds = 60
            period_seconds        = 30
            timeout_seconds       = 15
            failure_threshold     = 4
          }

          volume_mount {
            name       = "data"
            mount_path = "/var/lib/rabbitmq"
          }
        }
      }
    }

    volume_claim_template {
      metadata {
        name = "data"
      }
      spec {
        access_modes       = ["ReadWriteOnce"]
        storage_class_name = "do-block-storage"
        resources {
          requests = {
            storage = var.storage
          }
        }
      }
    }
  }
}

output "settings" {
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

output "management" {
  description = "How to open the management UI from this machine"
  value       = "kubectl -n ${var.namespace} port-forward svc/${local.full} 15672  →  http://localhost:15672"
}
